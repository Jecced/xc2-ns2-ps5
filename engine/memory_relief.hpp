// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <new>
#ifdef __PROSPERO__
#include <ps5platform/kernel.h>
#endif

namespace xc::ps5 {
// 共享池的最大连续空闲区只用作保守信号。每 8 次提交采样，恢复时要求连续三次达标。
struct Watermarks {
    static constexpr uint64_t low=384ull<<20, high=512ull<<20;
    bool lowMemory{};
    unsigned clearSamples{};
    bool update(uint64_t range,bool forced) {
        const bool before=lowMemory;
        if(forced || range<low) lowMemory=true;
        if(!lowMemory || forced || range<high) clearSamples=0;
        else if(++clearSamples>=3) {lowMemory=false;clearSamples=0;}
        return before!=lowMemory;
    }
};

// 仅在正常运行且余量充足时预留一次。不映射，不向业务返回该地址。
// 来宾页分配可能持有 VAMM 锁，紧急路径不得获取渲染、命令、纹理或堆锁。
struct DirectSpare {
    static constexpr size_t bytes=32u<<20;
    std::atomic<int64_t> offset{-1};
    template<class Release> bool release(Release giveBack) {
        const auto phys=offset.exchange(-1);
        if(phys<0) return false;
        if(giveBack(phys,bytes)) return true;
        offset.store(phys);
        return false;
    }
    bool release() {
#ifdef __PROSPERO__
        return release([](int64_t phys,size_t n){return !sceKernelReleaseDirectMemory(phys,n);});
#else
        return false;
#endif
    }
    void arm() {
#ifdef __PROSPERO__
        int64_t phys=0;
        if(!sceKernelAllocateDirectMemory(0,sceKernelGetDirectMemorySize(),bytes,65536,
                                          PS5_KERNEL_DIRECT_TYPE_CPU,&phys)) offset.store(phys);
#endif
    }
};
struct MemoryRelief {
    DirectSpare spare;
    std::atomic<bool> tight{},requested{};
    std::atomic<unsigned> events{},returned{},pageHits{},gpuHits{},cmdHits{},rescued{};
    std::atomic<void(*)()> trim{};
    void signal() {
        ++events;
        requested.store(true);
        if(spare.release()) ++returned;
    }
    bool conserve() const { return tight.load(std::memory_order_relaxed) || requested.load(std::memory_order_relaxed); }
    void trimCpu() {
        if(auto fn=trim.load()) fn();
    }
    template<class Insert>
    bool record(Insert insert) {
        try { return insert(); }
        catch(const std::bad_alloc&) { signal(); }
        try {
            if(!insert()) return false;
            ++pageHits;
            return true;
        } catch(const std::bad_alloc&) { return false; }
    }
    // 一次失败只重试一次。优先释放紧急余量，不循环扫堆或反复等待 GPU。
    template<class Request,class Failed>
    auto retry(Request request,Failed failed,std::atomic<unsigned>& hits) {
        auto rc=request();
        if(!failed(rc)) return rc;
        signal();
        rc=request();
        if(!rc) ++hits;
        return rc;
    }
};
inline MemoryRelief relief;
}
