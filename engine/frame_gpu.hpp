// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <array>
#include <cstdint>
#include <utility>

namespace xc::ps5 {
struct GpuWindow {
    unsigned samples{};
    double sum{},peak{};
    double mean() const { return samples ? sum/samples : -1.; }
};

// 两端由同一渲染线程从不同槽位乱序取回。序号不匹配时丢弃迟到的结果。
struct FrameGpu {
    struct Pair {
        uint64_t id{},first{},last{};
        unsigned ready{};
    };
    std::array<Pair,64> pairs{};
    uint64_t sequence{},building{},presenting{};
    GpuWindow window{};
    uint64_t start() {
        if (building) return 0;
        building=++sequence;
        pairs[building%pairs.size()]={building};
        return building;
    }
    uint64_t close(bool valid) {
        const auto id=std::exchange(building,0);
        return valid ? id : 0;
    }
    void reset() {
        building=presenting=0;
        pairs={};
        window={};
    }
    void stamp(uint64_t id,bool end,uint64_t ticks,unsigned bits,double period_ns) {
        if (!id || !bits || bits>64 || !(period_ns>0)) return;
        auto& p=pairs[id%pairs.size()];
        if (id!=p.id) return;
        (end?p.last:p.first)=ticks;
        p.ready|=end?2u:1u;
        if (p.ready!=3) return;
        p.id=0;
        const auto mask=UINT64_MAX>>(64-bits);
        const double ms=double((p.last-p.first)&mask)*period_ns*1e-6;
        if (!(ms>0 && ms<=1000.)) return;
        ++window.samples;
        window.sum+=ms;
        if (ms>window.peak) window.peak=ms;
    }
    GpuWindow take() { return std::exchange(window,GpuWindow{}); }
};
inline FrameGpu frame_gpu;
}
