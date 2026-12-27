// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <xc/runtime.hpp>
#include <array>
#include <cstdio>
#include <cstring>
#include <span>
#include <string>
#include <vector>
#include <sys/stat.h>

namespace xc::ps5::resume {
// 未完成的部件库采用独立版本号。游标和驱动数据放在同一个带校验的原子文件里。
struct Parts {
    uint32_t done{},pre{},fs{},cs{},extra{};
    bool valid() const {
        return done && done<10937 && (done<=60 ? done%12==0 : done%128==0) &&
            cs<=33 && cs<=done && (done<60 || cs==33) && pre<=done && fs<=done;
    }
};
static_assert(sizeof(Parts)==20);
inline CacheId partial(CacheId id) {
    id.abi^=0x465241474d454e54ull;
    return id;
}
inline uint64_t mix(uint64_t h,const void* p,size_t n) {
    auto* a=static_cast<const uint8_t*>(p);
    while(n--) h=(h^*a++)*1099511628211ull;
    return h;
}
// 调用方已校验驱动缓存。旁表再绑定包含数据校验值的文件头，回退或中断后不能误报命中。
inline uint64_t stamp(const std::string& path) {
    std::array<uint8_t,cache_header_size> h{};
    auto* f=std::fopen(path.c_str(),"rb");
    if(!f) return 0;
    bool ok=std::fread(h.data(),1,h.size(),f)==h.size();
    std::fclose(f);
    return ok?mix(1,h.data(),h.size()):0;
}
struct Ledger {
    std::string path;
    uint64_t source{},plan{};
    std::vector<uint64_t> rows;
    bool open(const std::string& dir,uint64_t id,uint64_t revision,bool restored) {
        source=id;plan=revision;
        path=dir+"/pipeline_forecast.bin.xc2-v1";
        rows.clear();
        struct stat st{};
        if(!source || !restored || stat(path.c_str(),&st) || !S_ISREG(st.st_mode) ||
           st.st_size<int64_t(cache_header_size+16) || st.st_size>int64_t(cache_header_size+8*400002) ||
           st.st_size%8) return false;
        uint64_t bound=stamp(dir+"/pipeline_cache.bin.xc2-v1");
        if(!bound) return false;
        rows.resize((st.st_size-cache_header_size)/8);
        if(!load_cache(path.c_str(),{0x464f524543415301ull,source,bound},
           {reinterpret_cast<uint8_t*>(rows.data()),rows.size()*8}) || rows[1]>1) {
            rows.clear();return false;
        }
        return rows[0]==plan && rows[1]==1;
    }
    template<class Range>
    void prepare(const Range& done,bool complete) {
        rows={plan,uint64_t(complete)};
        rows.insert(rows.end(),done.begin(),done.end());
    }
    bool write(const std::string& cache) const noexcept {
        if(!source || rows.size()<2 || rows.size()>400002) return false;
        uint64_t bound=stamp(cache);
        if(!bound) return false;
        try {
            return save_cache(path.c_str(),{0x464f524543415301ull,source,bound},
                {reinterpret_cast<const uint8_t*>(rows.data()),rows.size()*8})!=WriteResult::failed;
        } catch(...) {return false;}
    }
};
inline Ledger ledger;
}
