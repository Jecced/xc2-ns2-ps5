// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <vector>

namespace xc::prompt {
template<class Query>
struct Batch {
    const Query* queries;
    const size_t count;
    const std::vector<uint32_t>& skip;
    std::vector<std::vector<uint32_t>> results;
    Batch(const Query* q,size_t n,const std::vector<uint32_t>& omit)
        :queries(q),count(n),skip(omit),results(n) {}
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
