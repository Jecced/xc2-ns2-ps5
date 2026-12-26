// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "nx_cfi.hpp"
#include <algorithm>
extern "C" uint64_t xc_autia(uint64_t,uint64_t);
extern "C" uint64_t xc_autibsp(uint64_t,uint64_t);
namespace xc::compiler::unwind {
// 额外规则以 ABI 3 帧行的基址和下标匹配。使用本帧保存前的寄存器快照，避免先后次序覆盖来源。
inline bool restorable(const Cfi& cfi) {
    if(cfi.rows.size()!=cfi.flags.size()) return false;
    uint32_t previous=0;
    for(const auto& move:cfi.moves) {
        if(move.row<previous || move.row>=cfi.rows.size() || move.from>30 || move.to>30) return false;
        previous=move.row;
    }
    return true;
}
inline bool restore(const Cfi& cfi,const void* rows,uint32_t index,uint64_t cfa,
                    const uint64_t* before,uint64_t* after) {
    if(!before || !after || !rows || cfi.rows.data()!=rows ||
       index>=cfi.rows.size() || index>=cfi.flags.size()) return false;
    auto it=std::lower_bound(cfi.moves.begin(),cfi.moves.end(),index,
                             [](const auto& m,uint32_t i){return m.row<i;});
    for(;it!=cfi.moves.end() && it->row==index;++it) {
        if(it->from>30 || it->to>30) return false;
        after[it->to]=before[it->from];
    }
    const auto flags=cfi.flags[index];
    if(flags.signedReturn)
        after[30]=flags.keyB ? xc_autibsp(after[30],cfa) : xc_autia(after[30],cfa);
    return !(after[30]&3) && after[30]<(1ULL<<39);
}
}
