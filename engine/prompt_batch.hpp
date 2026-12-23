// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <vector>

namespace xc::prompt {
// 只索引当前版本的图集尺寸。上游增加任意新尺寸时，本轮自动退回完整注册表。
inline bool indexed(uint32_t w,uint32_t h) {
    return (w==512 && h==256) || (w==384 && h==192) || (w==576 && h==144) ||
           (w==184 && h==40) || (w==192 && h==160);
}
template<class Query>
struct Batch {
    const Query* queries;
    const size_t count;
    const std::vector<uint32_t>& skip;
    std::vector<std::vector<uint32_t>> results;
    Batch(const Query* q,size_t n,const std::vector<uint32_t>& omit)
        :queries(q),count(n),skip(omit),results(n) {}
    bool can_use_index() const {
        for(size_t i=0;i<count;++i)
            if(queries[i].size && !indexed(queries[i].width,queries[i].height)) return false;
        return true;
    }
    static bool shape(const Query& q,uint32_t w,uint32_t h,uint32_t layers) {
        return q.size && q.width==w && q.height==h && std::max(q.layers,1u)==layers;
    }
    bool candidate(uint32_t id,uint32_t w,uint32_t h,uint32_t layers) const {
        for(size_t i=0;i<count;++i)
            if(shape(queries[i],w,h,layers))
                return std::find(skip.begin(),skip.end(),id)==skip.end();
        return false;
    }
    void match(uint32_t id,uint32_t w,uint32_t h,uint32_t layers,int format,const void* bytes,size_t size) {
        if(!bytes) return;
        for(size_t i=0;i<count;++i) {
            const auto& q=queries[i];
            if(!shape(q,w,h,layers) || size<q.size || (q.nvn_format && q.nvn_format!=format)) continue;
            if(q.fingerprint ? q.fingerprint->matches(bytes,q.size) :
               q.data && std::memcmp(bytes,q.data,q.size)==0)
                results[i].push_back(id);
        }
    }
};
}
