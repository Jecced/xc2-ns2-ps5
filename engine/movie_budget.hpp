// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <atomic>
#include <cstddef>
#include <cstdint>
#ifdef __PROSPERO__
#include <ps5platform/kernel.h>
#endif

namespace xc::ps5 {
inline std::atomic<unsigned> large_movies{};

// 仅对实际打开的高分辨率 AV1 解码器计数。重置、连续过场、提前退出均可能交叠。
struct MovieSession {
    bool large=false;
    bool counted=false;
    void open() {
        if (large && !counted) { ++large_movies; counted=true; }
    }
    void close() {
        if (counted) { --large_movies; counted=false; }
    }
    ~MovieSession() { close(); }
    MovieSession()=default;
    MovieSession(const MovieSession&)=delete;
    MovieSession& operator=(const MovieSession&)=delete;
};

inline uint64_t movie_available() {
#ifdef __PROSPERO__
    int64_t start=0;
    size_t size=0;
    if (sceKernelAvailableDirectMemorySize(0,sceKernelGetDirectMemorySize(),65536,&start,&size)) return 0;
    return size;
#else
    return UINT64_MAX;
#endif
}

// 只在渲染线程访问。连续空闲区是保守信号，不能当作总剩余内存。
// 最多 16 张 4K 参考图加 64 MiB 交付和渲染余量。触发后等片尾回收完再恢复。
struct MovieBudget {
    static constexpr uint64_t threshold=(16ull*12+64)<<20;
    uint64_t next=0,resume=0,available=0;
    bool held=false;
    template<class Query> bool hold(uint64_t now,bool large,Query query) {
        if (!large) {
            next=0;
            if (held && !resume) resume=now+750000000ull;
            if (now>=resume) { held=false; resume=0; }
            return held;
        }
        resume=0;
        if (!held && now>=next) {
            next=now+200000000ull;
            available=query();
            held=available<threshold;
        }
        return held;
    }
};
}
