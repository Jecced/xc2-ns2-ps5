// SPDX-License-Identifier: GPL-3.0-or-later
// 已有入口仍按原来顺序组片，新入口独立提交，避免插入一条函数导致后续分片全部失效。
#pragma once
#include "nx_jobs.hpp"
#include <algorithm>
#include <vector>
namespace xc::compiler {
class NativePartition {
    NativeJobs& jobs;
    const size_t limit;
    std::vector<uint64_t> previous;
    std::string main,extra;
    void submit(std::string& code) {
        if(code.empty()) return;
        jobs.submit(std::move(code));
        code.clear();
    }
public:
    size_t added=0;
    NativePartition(NativeJobs& j,size_t bytes,std::vector<uint64_t> prior={}):
        jobs(j),limit(bytes),previous(std::move(prior)) {
        if(!bytes || bytes>16*1024*1024 || previous.size()>7*65536 ||
           !std::is_sorted(previous.begin(),previous.end()) ||
           std::adjacent_find(previous.begin(),previous.end())!=previous.end())
            throw std::invalid_argument("invalid partition");
    }
    // 清单只决定顺序。每条函数仍由当前转换器生成，缓存复用必须同时匹配内容和源码。
    void append(uint64_t address,const std::string& body) {
        if(body.empty() || !address || (address&3)) throw std::invalid_argument("invalid entry");
        const bool fresh=!previous.empty() && !std::binary_search(previous.begin(),previous.end(),address);
        auto& pending=fresh?extra:main;
        if(pending.size()+body.size()>limit) submit(pending);
        pending+=body;
        added+=fresh;
    }
    void finish() {
        submit(main);
        submit(extra);
        jobs.finish();
    }
};
}
