// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <atomic>
#include <algorithm>
#include <cstdint>

namespace xc::ps5 {
// 只给 60 Hz 的内部渲染同步预留时间。游戏步长、外层限帧与显示刷新率不变。
inline std::atomic<float> render_margin_s{};
inline int margin_us(int64_t requested, double outer_hz, bool playing) {
    if (!playing || !(outer_hz>=59.8 && outer_hz<=60.01)) return 0;
    return int(std::clamp<int64_t>(requested,0,1500));
}
inline float render_period(float step,bool limiter,float margin) {
    return limiter && step>0.01666f && step<0.01668f ? step-margin : step;
}
}
