// SPDX-License-Identifier: GPL-3.0-or-later
// 已有入口仍按原来顺序组片，新入口独立提交，避免插入一条函数导致后续分片全部失效。
#pragma once
#include "nx_jobs.hpp"
#include <algorithm>
#include <vector>
namespace xc::compiler {
struct ShardLayout {
    std::vector<uint64_t> ends,missing;
};
class NativePartition {
    NativeJobs& jobs;
    const size_t limit;
    std::vector<uint64_t> previous;
    const ShardLayout* layout=nullptr;
    uint64_t last=0;
    std::string main,extra;
    void submit(std::string& code) {
        if(code.empty()) return;
        jobs.submit(std::move(code));
        code.clear();
    }
public:
    size_t added=0;
    std::vector<uint64_t> ends;
    NativePartition(NativeJobs& j,size_t bytes,std::vector<uint64_t> prior={}):
        jobs(j),limit(bytes),previous(std::move(prior)) {
        if(!bytes || bytes>16*1024*1024 || previous.size()>7*65536 ||
           !std::is_sorted(previous.begin(),previous.end()) ||
           std::adjacent_find(previous.begin(),previous.end())!=previous.end())
            throw std::invalid_argument("invalid partition");
    }
    NativePartition(NativeJobs& j,size_t bytes,const ShardLayout* map):
        NativePartition(j,bytes) {layout=map;}
    // 清单只决定顺序。每条函数仍由当前转换器生成，缓存复用必须同时匹配内容和源码。
    void append(uint64_t address,const std::string& body) {
        if(body.empty() || !address || (address&3)) throw std::invalid_argument("invalid entry");
        const bool fresh=layout?std::binary_search(layout->missing.begin(),layout->missing.end(),address):
            !previous.empty() && !std::binary_search(previous.begin(),previous.end(),address);
        auto& pending=fresh?extra:main;
        // 固定旧分片末尾。允许单片小幅增长，避免一个函数变长导致其后所有分片重编。
        const auto cap=layout && !fresh?std::min<size_t>(16u<<20,limit+limit/2):limit;
        if(!pending.empty() && pending.size()+body.size()>cap) {
            if(!fresh) ends.push_back(last);
            submit(pending);
        }
        pending+=body;
        if(!fresh) {
            last=address;
            if(layout && std::binary_search(layout->ends.begin(),layout->ends.end(),last)) {
                ends.push_back(last);
                submit(main);
            }
        }
        added+=fresh;
    }
    void finish() {
        if(!main.empty()) ends.push_back(last);
        submit(main);
        submit(extra);
        jobs.finish();
    }
};
}
