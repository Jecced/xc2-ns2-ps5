// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <atomic>
#include <cstddef>

namespace xc::compiler {
// 当前 SDK 按线程分配最多八个带锁的进程堆。不能在分配器内部用动态容器登记。
// 链接检查排除可提前销毁这些堆的版本。容量超出时只跳过额外堆的主动收缩。
struct StartupHeaps {
    std::atomic<void*> spaces[8]{};

    void remember(void* heap,size_t capacity,int locked) noexcept {
        if(!heap || capacity || !locked) return;
        for(auto& slot:spaces) {
            void* empty=nullptr;
            if(slot.compare_exchange_strong(empty,heap) || empty==heap) return;
        }
    }

    struct Stats {unsigned visited=0,released=0;};
    template<class Trim>
    Stats trim(Trim request) const {
        Stats stats;
        for(auto& slot:spaces) {
            if(auto* heap=slot.load()) {
                ++stats.visited;
                // 由分配器在自己的锁内判定可归还的完整空闲段，不移动存活对象。
                stats.released+=request(heap,0)!=0;
            }
        }
        return stats;
    }
};
}
