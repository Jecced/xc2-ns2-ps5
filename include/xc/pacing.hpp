// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "fg_adaptive.h"

namespace xc {
enum class Method { off, mihawk, lsfg };
enum class Mode { adaptive, double_rate };
struct Size {
    uint32_t w{}, h{};
    bool operator==(const Size&) const = default;
    bool valid() const { return w && h; }
};
struct Settings {
    Method method = Method::off;
    Mode mode = Mode::adaptive;
    Size workspace{};
    double hz = 60;
    bool low_latency = true;
    bool operator==(const Settings&) const = default;
};
struct Sample {
    uint64_t ns;
    Size source;
    unsigned queued{};
    bool paired{}, cut{}, repeated{};
    unsigned span{}; // 0 沿用送显时间，1 或 2 表示本次视图跨过的刷新周期数。
    bool continuous_turn{};
};
struct Decision {
    bool capture{}, reset{}, generate{};
};
struct Counts {
    uint64_t real{}, gen{}, rep{}, deferred{}, resets{};
    uint64_t out() const { return real + gen + rep; }
};

// 一个送显线程拥有一个实例。每次 begin 之后由调用方报告实际提交结果。
class Pacer {
    Settings settings{};
    FgAdaptive clock{};
    Size source{};
    Decision pending{};
    bool active{}, repeat{}, history{}, linked{};
    Counts counts{};
public:
    const Counts& stats() const { return counts; }
    void invalidate() {
        fg_adaptive_reset(&clock);
        history = linked = false;
    }
    bool configure(Settings next) {
        if (active || (next.method != Method::off && !next.workspace.valid())) return false;
        if (settings != next) {
            settings = next;
            invalidate();
        }
        return true;
    }
    bool begin(Sample f, Decision& result) {
        if (active) return false;
        active = true;
        repeat = f.repeated;
        pending = {};
        if (repeat || !f.source.valid() || !f.ns || settings.method == Method::off) {
            invalidate();
        } else {
            if (source != f.source || f.cut) invalidate();
            source = f.source;
            // 镜头分配的两次刷新只属于本次视图。退出联动后重新计时，
            // 不能让上一次未分配到的图像拆分下一次正常的短步。
            const bool controlled = settings.mode == Mode::adaptive && (f.span == 1 || f.span == 2);
            if (linked && !controlled) fg_adaptive_reset(&clock);
            linked = controlled;
            const auto period=fg_output_period(settings.hz);
            const auto previous=clock.last;
            auto plan=fg_adaptive_step(&clock,f.ns,period);
            pending.capture = true;
            // 只容许同一视图连续旋转时保留已排好的双步。停顿超过四个周期、
            // 切场、视图丢失和重复显示仍然清历史。
            const bool recover=linked && f.span==2 && f.continuous_turn && previous && f.ns>previous &&
                               f.ns-previous<=uint64_t(4*period);
            pending.reset = !history || (plan == FG_BYPASS && !recover);
            if (pending.reset) ++counts.resets;
            const bool need = linked ? f.span == 2 : settings.mode == Mode::double_rate || plan == FG_INSERT;
            if (need && !pending.reset) {
                if (fg_adaptive_busy(f.queued, f.paired, settings.low_latency)) {
                    ++counts.deferred;
                    fg_adaptive_defer(&clock);
                } else pending.generate = true;
            }
        }
        result = pending;
        return true;
    }
    // real 表示本次基础画面被接受。generated 表示生成图也已被接受。
    bool finish(bool real, bool generated, uint64_t pair_wait_ns = 0) {
        if (!active || (generated && !pending.generate)) return false;
        active = false;
        if (real) ++(repeat ? counts.rep : counts.real);
        if (generated) {
            ++counts.gen;
            if (settings.mode == Mode::adaptive) fg_adaptive_submitted(&clock);
            clock.pair_wait = pair_wait_ns;
        } else if (pending.generate) {
            ++counts.deferred;
            fg_adaptive_defer(&clock);
        }
        history = real && pending.capture;
        if (!history) invalidate();
        return true;
    }
};
} // namespace xc
