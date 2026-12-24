// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <atomic>
#include <algorithm>
#include <cstdint>

namespace xc::ps5 {
// 只给 60 Hz 的内部渲染同步预留时间。游戏步长、外层限帧与显示刷新率不变。
inline std::atomic<float> render_margin_s{};
inline std::atomic<int> margin_limit_us{1500};
// 仅成功交给 60 Hz FIFO 的基础帧可充当节拍来源。交换链失效或超时即恢复软件限速。
inline std::atomic<uint64_t> fifo_stamp{};
inline std::atomic<bool> fifo_clock{};
inline bool fifo_output(double hz,bool fifo,bool adaptive_or_off) {
    return fifo && adaptive_or_off && hz>=59.8 && hz<=60.01;
}
inline bool fresh_present(uint64_t now,uint64_t last) {
    return last && now>=last && now-last<50000000ull;
}
// 演出只交接渲染等待。目标不是 60 Hz、菜单、停帧和旧播放器均不参与。
inline bool pace_scene(bool field,bool event,bool paused,bool unpaced,bool legacy_movie) {
    return (field || event) && !paused && !unpaced && !legacy_movie;
}
// 仅在本次边界确实经过外层限帧后交接。其他线程和跳过边界继续原等待。
struct Boundary {
    bool paced=false, release=false, sampled=false, probe=false, continuous=false;
    bool fifo=false;
    unsigned frames=0, handed=0, polls=0, steps=0, synced=0;
    double seconds=0;
    uint64_t start=0;
    void begin() { paced=release=sampled=probe=continuous=fifo=false; }
    bool fill_gap(bool main,bool driver) const {
        return continuous && main && !driver && !paced && !probe;
    }
    void finish(bool enabled,int margin) { release=enabled && (paced || probe) && margin>0; }
    void sample(float step) {
        if (!sampled) { sampled=true; seconds+=step; ++steps; }
    }
};
inline bool in_probe(bool armed,bool field,uint64_t elapsed) {
    return armed && field && elapsed>=24000000000ull && elapsed<61000000000ull;
}
inline thread_local Boundary boundary;
// 送显线程每秒更新一次。主线程只在帧边界读取上限，不改变补帧器的刷新周期。
struct MarginFeedback {
    int cap=1200;
    unsigned calm=0;
    int update(bool adaptive,unsigned missed,unsigned busy,double sync_ms) {
        if (!adaptive) { cap=1200; calm=0; return 1500; }
        if (missed || busy || sync_ms>1.8) {
            cap=std::max(600,cap-(missed>=2 ? 200 : 100));
            calm=0;
        } else if (sync_ms<1.0) {
            if (++calm>=2) { cap=std::min(1500,cap+50); calm=0; }
        } else calm=0;
        return cap;
    }
};
inline int margin_us(int64_t requested, double outer_hz, bool playing) {
    if (!playing || !(outer_hz>=59.8 && outer_hz<=60.01)) return 0;
    return int(std::clamp<int64_t>(requested,0,1500));
}
inline float render_period(float step,bool limiter,float margin,bool release=false) {
    if (!limiter || !(step>0.01666f && step<0.01668f)) return step;
    return release ? 0.f : step-margin;
}
}
