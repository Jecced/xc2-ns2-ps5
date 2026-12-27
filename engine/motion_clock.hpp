// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace xc::ps5 {
// 游戏计算的步长没有覆盖相邻两次主循环边界之间的全部时间。
// 只在自适应补帧接管的连续游玩段校准微小偏差，保留主动变速、暂停和长帧。
struct MotionInterval {
    uint64_t previous{};
    float sample(float game,uint64_t now) {
        const auto before=previous;
        previous=now;
        if (!before || now<=before || !(game>=.003f && game<.03325f)) return game;
        const double wall=double(now-before)*1e-9;
        if (wall<.003 || wall>=.03325 || std::abs(wall-game)>.0005) return game;
        return static_cast<float>(wall);
    }
};
inline thread_local MotionInterval motion_interval;

// 显示队列可以连续送出等间隔的图像，但主线程会在长等待之后立即运行一帧。
// 过滤的是原始时间间隔，不保留任何摇杆值，也不改变计时器本身。
class MotionClock {
public:
    // 由 59.94/60 Hz 队列接管限速时使用。下限是目标周期，实际步长仍按累计时间校正。
    static constexpr double period=1001./60000.;
    static constexpr double slow=1./30.;

    void reset() { *this={}; }

    float advance(float elapsed,bool active) {
        // 原来对超时、暂停和非游玩画面的处理保持不变。
        if (!active || !(elapsed>=.003f && elapsed<1.f/30)) {
            reset();
            return elapsed;
        }
        // phase 是实际累计时间与已用时间之差。四帧窗口抵消长短交替，
        // 同时允许帧率真的下降时跟上新的平均帧长。
        const double due=phase+elapsed;
        error[cursor++ & 3]=due-rate;
        const double mean=(error[0]+error[1]+error[2]+error[3])*.25;
        // 快速项修正本帧，慢速项跟踪基准帧长。后者增益取前者的 1/16。
        const double next=rate+mean/8;
        rate=std::clamp(rate+mean/128,period,slow);
        // 误差不累积到下一整帧以上，也不扩大游戏原有的步长上限。
        const double bounded=std::clamp(next,due-period,due+period);
        const auto applied=static_cast<float>(std::clamp(bounded,.003,slow));
        phase=due-applied;
        return applied;
    }

private:
    std::array<double,4> error{};
    double rate=period,phase=0;
    unsigned cursor=0;
};
inline thread_local MotionClock motion_clock;
}
