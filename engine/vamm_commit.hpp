// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
namespace xc::ps5 {
// 让游戏按 64 KiB 提交的小页优先聚集在大空闲区的上部，减少它们切碎渲染图像的空间。
// 这是查找起点，不作预留，也不限制游戏可以使用的总量。
inline constexpr uint64_t guest_span=7ull<<30;
constexpr int64_t guest_page_hint(int64_t end,int64_t begin,uint64_t bytes,uint64_t unit) {
    if (begin<0 || begin>=end || bytes>uint64_t(end-begin) || bytes<=guest_span ||
        !unit || (unit&(unit-1))) return 0;
    const uint64_t floor=(uint64_t(begin)+bytes-guest_span)&~(unit-1);
    return floor>=uint64_t(begin)?int64_t(floor):0;
}

// 外层持有 VAMM 锁。新分配的单元以零掩码暂存，整段成功后才更新有效页。
// 失败时仅撤销本次创建的单元，既有映射和同单元内其他页保持原样。
template<class Units, class Allocate, class Undo, class Mask>
bool commit_units(Units& units, uint64_t first, uint64_t end, uint64_t step,
                  Allocate allocate, Undo undo, Mask mask) {
    for (uint64_t u=first;u<end;u+=step) {
        if (units.find(u)!=units.end()) continue;
        if (allocate(u)) continue;
        for (uint64_t v=first;v<u;v+=step) {
            auto it=units.find(v);
            if (it==units.end() || it->second.mask) continue;
            if (undo(v,it->second.phys)) units.erase(it);
        }
        return false;
    }
    for (uint64_t u=first;u<end;u+=step) units.find(u)->second.mask|=mask(u);
    return true;
}
}
