// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <atomic>
#include <cstdint>

namespace xc::ps5 {
// 一张基础画面占用一或两个显示周期。0 表示交回原来的送显调度。
// 3.0.1 从主循环更新到提交对应视图隔两次调用。以提交时捕获的值为准，
// 不在较晚的 GPU 执行时读取新的决定，也不增加待渲染的画面数量。
struct MotionPlan {
    unsigned pending{},previous{},current{};
    int64_t last{};
    double phase{},carry{},mean{},balance{};
    bool saturated{};

    void reset() { *this={}; }
    float bypass(float filtered) {
        phase=carry=0;
        pending=previous=current=0;
        return filtered;
    }
    float advance(float elapsed,float filtered,int64_t period_ns) {
        if (period_ns!=last) reset();
        if (period_ns<16660000 || period_ns>16730000 ||
            !(elapsed>=.003f && elapsed<.03325f)) {
            reset();
            return filtered;
        }
        last=period_ns;
        const double tick=period_ns*1e-9;
        // 高负载时很难提前两次更新预测哪一帧能拿到空闲图像。平均每七张或更少
        // 就需要补一张时，由送显端按实际时间决定；回到每九张才补一张再联动。
        // 此时仍然平滑镜头并正常生成帧，两条路径都不等待额外的交换链图像。
        if (!mean) mean=tick;
        mean+=(elapsed-mean)/48;
        saturated=mean>tick*(saturated ? 10./9. : 8./7.);
        if (!(filtered>=.003f && filtered<=1.f/30)) return bypass(filtered);
        // 切换时不丢掉相对于平滑时钟的余量。摊回后续帧，防止反复跨越边界后游戏变慢。
        if (saturated) {
            const auto dt=static_cast<float>(std::clamp(filtered+std::clamp(balance,-.00045,.00045),
                                                       .003,1./30));
            balance+=double(filtered)-dt;
            return bypass(dt);
        }
        // 直接使用真实耗时判断下一张图要跨几个刷新点。把时间离散化的余数留给后续帧。
        phase+=elapsed-tick;
        const bool pair=phase>=tick*.90;
        if (pair) phase-=tick;
        if (phase<-tick) {
            carry+=phase+tick;
            phase=-tick;
        }
        // 恰好传 1/30 会让原更新器抛掉半步余量。把短少的部分分摊回后续单帧。
        const double repayment=carry>.001 ? .00125 : .0003;
        const float applied=pair ? .03275f : float(tick+std::clamp(carry,-.0003,repayment));
        carry+=(pair?2:1)*tick-applied;
        if (!(carry>=-.004 && carry<=.004)) return bypass(filtered);
        balance+=double(filtered)-applied;
        current=previous;
        previous=pending;
        pending=pair?2:1;
        return applied;
    }
};
inline thread_local MotionPlan motion_plan;
inline std::atomic<int64_t> motion_period{};
inline std::atomic<unsigned> planned_span{};
inline thread_local unsigned rendering_span{};
struct MotionScope {
    unsigned old=rendering_span;
    explicit MotionScope(unsigned next) { rendering_span=next; }
    MotionScope(const MotionScope&)=delete;
    MotionScope& operator=(const MotionScope&)=delete;
    ~MotionScope() { rendering_span=old; }
};
}
