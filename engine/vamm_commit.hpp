// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
namespace xc::ps5 {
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
