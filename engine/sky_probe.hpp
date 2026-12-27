// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <cstdint>

namespace xc::sky {
// 面板只发送一次请求。计时、匹配和计数都留在渲染线程，不写配置。
inline std::atomic<uint64_t> request{};
inline uint64_t now_ms() {
    using namespace std::chrono;
    return uint64_t(duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
}
struct Probe {
    uint64_t start{};
    unsigned second=12,matched{},extracts{};
    bool cut=false;
    template<class Report>
    void extract(uint64_t current,Report report) {
        const auto requested_ms=request.load(std::memory_order_relaxed);
        if(!requested_ms) {cut=false;return;}
        if(requested_ms!=start) {
            start=requested_ms;
            second=12;
            matched=extracts=0;
        }
        // 控件关闭后的单调时钟。暂停、卡顿或切回桌面都不会延长干预时间。
        const uint64_t elapsed=current>=start ? current-start : 0;
        const unsigned next=elapsed>=12000?12:unsigned(elapsed/1000);
        cut=next>=4 && next<8;
        if(next!=second || next==12) {
            second=next;
            report(second,cut,matched,extracts);
        }
        if(next==12) {
            auto expected=requested_ms;
            request.compare_exchange_strong(expected,0,std::memory_order_relaxed);
        } else ++extracts;
    }
    void applied() { if(cut) ++matched; }
};
inline Probe probe;
inline const void* tone_shader{};

// 以真实提交的画面为单位。首段连续采样，切换前后加密，长时间停顿不会补采。
struct Window {
    uint64_t start{},present{};
    unsigned frame{},ms{},phase{},in_phase{},taken{},last{};
    bool selected{},blur{};
    void tick(uint64_t id,uint64_t now,uint64_t p) {
        if(!id || now<id || now-id>=12000) {selected=false;return;}
        if(start==id && present==p) return;
        if(start!=id) {*this={};start=id;}
        present=p;
        ++frame;
        ms=unsigned(now-id);
        if(phase!=ms/4000) {phase=ms/4000;in_phase=0;}
        ++in_phase;
        selected=in_phase<=(phase==0?12u:4u) || ms-last>=500 || ms%4000>=3950;
        if(selected) last=ms;
        taken=0;
        blur=false;
    }
};

// 从浮点位域读出 HDR 值，保留超白及非有限值。半精度和 R11G11B10 共用五位指数。
inline float unpack(unsigned v,unsigned bits) {
    const unsigned e=(v>>bits)&31, m=v&((1u<<bits)-1);
    if(e==31) return m?NAN:INFINITY;
    return std::ldexp(float(m+(e?1u<<bits:0)),int(e?e:1)-15-int(bits));
}
inline float half(const uint8_t* src) {
    uint16_t v;
    std::memcpy(&v,src,sizeof v);
    return (v&32768?-1.f:1.f)*unpack(v,10);
}
struct Stats {
    double sum[2]{};
    float peak{};
    unsigned n[2]{},white{},invalid{};
    void add(unsigned side,float r,float g,float b) {
        if(!std::isfinite(r)||!std::isfinite(g)||!std::isfinite(b)) {++invalid;return;}
        const float y=r*0.2126f+g*0.7152f+b*0.0722f;
        sum[side]+=y;
        ++n[side];
        if(y>peak) peak=y;
        if(r>=0.95f && g>=0.95f && b>=0.95f) ++white;
    }
    double mean(unsigned side) const {return n[side]?sum[side]/n[side]:0.;}
};
}
