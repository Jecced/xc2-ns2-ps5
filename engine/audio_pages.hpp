// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "boot_cache.hpp"
#include <cstring>

namespace xc::pack {
// 3.0.1 进场的两个音效库和一段音乐。按包内目录的范围向两端对齐，
// 避免首个小读命中后，下一次连续读取仍要从压缩流开头解码。
inline constexpr uint64_t audio_page_size=65536;
struct AudioSite {
    const char* name;
    uint64_t request, length;
    constexpr uint64_t page() const { return request-request%audio_page_size; }
    constexpr uint64_t bytes() const {
        return (request-page()+length+audio_page_size-1)/audio_page_size*audio_page_size;
    }
};
inline constexpr AudioSite audio_sites[]={
    {"sound/se.pck",87255609,4127830},
    {"sound/se.pck",302273467,89866},
    {"sound/music.pck",398966440,11521621}
};

class AudioPages {
    struct Page {
        const Entry* file;
        uint64_t start;
        std::vector<uint8_t> bytes;
    };
    std::vector<Page> pages;
    std::atomic<unsigned> mask{};
public:
    // 挂载后、创建工作线程前一次性校验，任一页无效都走原读取器。
    bool load(const Index& index,const std::string& path) {
        BootCache cache;
        if (!index.images.count(0) || !cache.open_readonly(path,index.archive_id)) return false;
        const auto& tree=index.images.at(0);
        std::vector<Page> checked;
        for (auto site:audio_sites) {
            auto it=tree.find(site.name);
            if (it==tree.end() || it->second.codec!=1) return false;
            Page p{&it->second,site.page(),std::vector<uint8_t>(site.bytes())};
            if (!cache.get(*p.file,p.start,p.bytes.data(),p.bytes.size())) return false;
            checked.push_back(std::move(p));
        }
        pages.swap(checked);
        return true;
    }
    bool copy(const Entry& file,uint64_t pos,void* out,size_t len) {
        if (!len || !out) return false;
        for (unsigned i=0;i<pages.size();++i) {
            const auto& p=pages[i];
            if (p.file!=&file || pos<p.start || len>p.bytes.size() || pos-p.start>p.bytes.size()-len) continue;
            std::memcpy(out,p.bytes.data()+(pos-p.start),len);
            mask.fetch_or(1u<<i,std::memory_order_relaxed);
            return true;
        }
        return false;
    }
    unsigned hits() const { return mask.load(std::memory_order_relaxed); }
};
}
