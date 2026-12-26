// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "turn_clock.hpp"
#include <ps5platform/videoout.h>
#include <cstdio>
#include <memory>
#include <new>
#include <string>
#include <thread>

// 沿用渲染驱动自己打开的输出。只观察，不新开输出、不提交画面、不占用远程游玩。
namespace xc::turn {
inline std::atomic<int> device{-1};
struct Flip { uint64_t us,count,argument; };
inline void sample_flips(std::string dir) {
    constexpr unsigned max_frames=5400;
    std::unique_ptr<Flip[]> rows(new(std::nothrow) Flip[max_frames]);
    if (!rows) return;
    unsigned n=0;
    // 由自动输入线程发布起点。到时仍未启动则放弃，不干扰加载。
    for (unsigned i=0;i<1200 && elapsed()<33000000000ull;i++)
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    const int h=device.load();
    if (h<0 || !elapsed()) return;
    while (n<max_frames && elapsed()<69000000000ull) {
        alignas(64) uint64_t state[PS5_VIDEO_OUT_FLIP_STATUS_WORDS]{};
        if (sceVideoOutWaitVblank(h)<0 || sceVideoOutGetFlipStatus(h,state)<0) break;
        // 时间戳是垂直同步后读取状态的时间，不能用作面板响应时间。
        rows[n++]={elapsed()/1000,state[0],state[PS5_VIDEO_OUT_FLIP_STATUS_SHOWN_ARGUMENT]};
    }
    if (auto* f=std::fopen((dir+"/turn.flip").c_str(),"wb")) {
        bool ok=std::fwrite(rows.get(),sizeof(Flip),n,f)==n;
        if (std::fclose(f)!=0 || !ok) std::fprintf(stderr,"XC2: flip trace incomplete\n");
    }
    if (auto* f=std::fopen((dir+"/turn.cpu").c_str(),"wb")) {
        bool ok=true;
        for (auto& point:points) {
            uint32_t tick=point.load(std::memory_order_acquire);
            if (!tick) break;
            if (std::fwrite(&tick,sizeof(tick),1,f)!=1) { ok=false; break; }
        }
        if (std::fclose(f)!=0 || !ok) std::fprintf(stderr,"XC2: clock trace incomplete\n");
    }
}
}
extern "C" int __real_sceVideoOutOpen(int32_t,int32_t,int32_t,const void*);
extern "C" int __wrap_sceVideoOutOpen(int32_t user,int32_t bus,int32_t index,const void* p) {
    const int h=__real_sceVideoOutOpen(user,bus,index,p);
    if (h>=0) xc::turn::device.store(h);
    return h;
}
