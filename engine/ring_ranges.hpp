// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <algorithm>

namespace xc::ps5 {
// 回放线程独占。用半开区间记录仍在飞行中的写入以及本段已读的地址。
// 只合并末尾相接或相交的记录，表满、地址溢出时拒绝提前复用。
template<unsigned N> struct RingRanges {
    struct Span { uint64_t lo,hi; };
    Span spans[N];
    unsigned count=0;
    bool valid=true;
    void clear() { count=0; valid=true; }
    bool add(uint64_t lo,uint64_t size) {
        if (!valid || !size || size>UINT64_MAX-lo) return valid=false;
        const auto hi=lo+size;
        if (count) {
            auto& last=spans[count-1];
            if (lo<=last.hi && last.lo<=hi) {
                last={std::min(lo,last.lo),std::max(hi,last.hi)};
                return true;
            }
        }
        if (count==N) return valid=false;
        spans[count++]={lo,hi};
        return true;
    }
    bool disjoint(uint64_t lo,uint64_t size) const {
        if (!valid || !size || size>UINT64_MAX-lo) return false;
        for (unsigned i=0;i<count;++i)
            if (lo<spans[i].hi && spans[i].lo<lo+size) return false;
        return true;
    }
};
}
