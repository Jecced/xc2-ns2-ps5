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
    double phase{},carry{},mean{};
    // 主循环一度停止时已经错过的时间，不能再算成显示队列欠下的帧。
    double late{};
    bool saturated{};
    double threshold=.68;

    void reset() { *this={}; }
    void schedule(unsigned span) {
        current=previous;
        previous=pending;
        pending=span;
    }
    float bypass(float elapsed,float filtered,double due,double limit) {
        // 只保留一笔时间差。切换调度时延续它，不能让反复经过边界的误差累加。
        float dt=elapsed;
        if (elapsed<1.f/30 && filtered<1.f/30) {
            // 滤波本身允许短长帧抵消。仅在差额超过 5 毫秒后才缓慢校正。
            const double error=due-filtered;
            const double adjust=error-std::clamp(error,-.005,.005);
            const auto smooth=float(std::clamp(filtered+std::clamp(adjust,-.00045,.00045),.003,1./30));
            if (due-smooth>=-limit && due-smooth<=limit) dt=smooth;
        }
        phase=due-dt;
        carry=0;
        // 负载改变不会取消已经送入渲染队列的两张视图。
        schedule(0);
        return dt;
    }
    // 当第二张图取早了，驱动会等前一张图释放。适当推迟下次双步，
    // 不改刷新周期，不把等待时间额外加进游戏时钟。-1 表示本次没有新样本。
    void observe(int wait_us) {
        if (wait_us<0) return;
        if (wait_us>4500) threshold+=std::min(.12,(wait_us-4000)/70000.);
        else if (wait_us<500) threshold-=.018;
        threshold=std::clamp(threshold,.32,1.66);
    }
    float advance(float elapsed,float filtered,int64_t period_ns,int wait_us=-1) {
        if (period_ns!=last) {
            reset();
            wait_us=-1;
        }
        if (period_ns<16660000 || period_ns>16730000 ||
            (!last && elapsed>=.0415f) ||
            !(elapsed>=.003f && elapsed<.0665f) ||
            !(filtered>=.003f && filtered<.0665f)) {
            reset();
            return filtered;
        }
        last=period_ns;
        const double tick=period_ns*1e-9;
        // 4K 常见的 45 到 52 帧仍按同一个计划处理。双步过密时单步
        // 无法摊完时间差，按时间调度，恢复后再接管。
        if (!mean) mean=tick;
        mean+=(elapsed-mean)/48;
        saturated=mean>tick*(saturated ? 1.50 : 1.65);
        // 约 40 毫秒的等待可能漏过两个刷新点。把额外耗时和正常节奏分开，
        // 避免紧接着连续申请多组图像，导致渲染线程越等越久。
        double adjusted=elapsed;
        if (!saturated && elapsed>=.0415f) {
            const double lost=tick*std::clamp(int((elapsed-mean)/tick+.5),1,3);
            if (late+lost>4*tick) return bypass(elapsed,filtered,phase+carry+elapsed,1.8*tick);
            late+=lost;
            adjusted-=lost;
        }
        const double due=phase+carry+adjusted;
        const double limit=1.8*tick;
        if (saturated) return bypass(elapsed,filtered,due,limit);
        // 直接使用真实耗时判断下一张图要跨几个刷新点。把时间离散化的余数留给后续帧。
        phase+=adjusted-tick;
        observe(wait_us);
        const bool pair=phase>=tick*threshold;
        if (pair) phase-=tick;
        if (phase<-tick) {
            carry+=phase+tick;
            phase=-tick;
        }
        // 过于接近 1/30 会让一部分双步视图只前进半步。把短少的部分分摊回单帧。
        const double repayment=carry>.001 ? .00125 : .0003;
        const double correction=std::clamp(carry,-.0003,repayment);
        // 只给单步缓慢补回时间。每步总校正仍不超过 1.25 毫秒。
        const double bonus=pair ? 0 : std::min({late,.00055,.00125-correction});
        const float applied=pair ? .03275f : float(tick+correction+bonus);
        carry+=(pair?2:1)*tick-applied+bonus;
        if (carry<-.004 || carry>.004 || due+bonus-applied<-limit || due+bonus-applied>limit)
            return bypass(float(adjusted),filtered,due,limit);
        late-=bonus;
        schedule(pair?2:1);
        return applied;
    }
};
inline thread_local MotionPlan motion_plan;
inline std::atomic<int64_t> motion_period{};
inline std::atomic<int> image_wait_us{-1};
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
