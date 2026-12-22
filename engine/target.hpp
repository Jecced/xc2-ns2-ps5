// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <tuple>

namespace xc::ps5 {
// 优先满足 60 帧，再在同档选择最高至 4K，优先使用与目标同步的 60/59.94 模式。
inline auto display_rank(unsigned w,unsigned h,unsigned mhz) {
    auto near=[](unsigned x,unsigned a,unsigned b){return x>=a && x<=b;};
    bool uhd=w==3840 && h==2160;
    int sync=near(mhz,59000,61000)?2:near(mhz,118000,122000)?1:0;
    return std::tuple{mhz>=59000,uhd,uint64_t(w)*h,sync,mhz};
}
inline double target_rate(double hz) {
    if (hz>=118 && hz<=122) hz*=.5;
    return hz>=24 && hz<60 ? hz : 60.;
}
inline std::atomic<float> low_hz{160},high_hz{320};
inline std::atomic<int> strength{100};
inline std::atomic<bool> pulse{};
struct Motors {
    unsigned char low{},high{};
    bool operator==(const Motors&) const=default;
};
struct Rumble {
    uint64_t until{},test_until{};
    uint16_t low{},high{};
    void request(uint64_t now,uint16_t l,uint16_t h,uint32_t ms) {
        low=l;
        high=h;
        until=now+uint64_t(std::clamp(ms,1u,500u))*1000000;
    }
    Motors value(uint64_t now,int pct,bool preview=false) {
        if (preview) test_until=now+180000000;
        auto scale=[&](uint16_t v) {
            return static_cast<unsigned char>((unsigned(v)*std::clamp(pct,0,100)+12850)/25700);
        };
        if (now<test_until) return {scale(40000),scale(22000)};
        return now<until ? Motors{scale(low),scale(high)} : Motors{};
    }
};
}
