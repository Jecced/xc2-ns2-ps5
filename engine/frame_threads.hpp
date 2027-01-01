// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <atomic>
#include <cstdint>

namespace xc::threads {
// 仅在真机测过的可用掩码下分组。编号是逻辑处理器，不假定物理核拓扑。
inline constexpr uint64_t tested=0x1fff, workers=0xff, submit=0x100, replay=0x400;
static_assert(!((workers&submit)|(workers&replay)|(submit&replay)));
static_assert(((workers|submit|replay)&~tested)==0);
inline std::atomic<bool> active{false};
inline thread_local uint64_t current=0;

template<class Get,class Set>
bool start(bool enabled,Get get,Set set) {
    uint64_t allowed=0;
    if (!enabled || get(&allowed)!=0 || allowed!=tested || set(workers)!=0) return false;
    active.store(true);
    return true;
}

template<class Set>
bool place(uint64_t target,Set set) {
    if (!active.load()) return true;
    // 子线程可能继承了创建者较窄的掩码。在各自首次进入角色时重新分配。
    if (current==target) return true;
    if (target!=workers && target!=submit && target!=replay) return false;
    if (set(target)!=0) return false;
    current=target;
    return true;
}
}
