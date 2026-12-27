// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <atomic>
#include <cstddef>
#include <pthread.h>

namespace xc::compiler {
// dlmalloc 的参数由所有 mspace 共享。只允许在进程第一次创建堆前设置，
// 不能在各编译线程内部切换。这里先于分配器可用，不使用会分配内存的容器。
template<auto Configure>
struct HeapTuning {
    static inline constinit pthread_once_t first=PTHREAD_ONCE_INIT;
    static inline constinit std::atomic<bool> applied{};
    // 减少大任务与长寿命小对象共用堆段造成的空洞，保留直接映射阈值。
    static constexpr int growMiB=4;
    static constexpr int directMiB=2;
    static void set() {
        // PS5 SDK 的 dlmalloc 2.8.6 中分别为 M_GRANULARITY 和 M_MMAP_THRESHOLD。
        constexpr int granularity=-2,mmapThreshold=-3;
        applied=Configure(granularity,growMiB<<20) && Configure(mmapThreshold,directMiB<<20);
    }
    static void before_create() {
        pthread_once(&first,set);
    }
};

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
