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
    bool active{}, repeat{}, history{}, planned_pair{}, retry{};
    Counts counts{};
public:
    const Counts& stats() const { return counts; }
    void invalidate() {
        fg_adaptive_reset(&clock);
        history = planned_pair = retry = false;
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
        planned_pair = false;
        if (repeat || !f.source.valid() || !f.ns || settings.method == Method::off) {
            invalidate();
        } else {
            if (source != f.source || f.cut) invalidate();
            source = f.source;
            auto plan = fg_adaptive_step(&clock, f.ns, fg_output_period(settings.hz));
            pending.capture = true;
            pending.reset = !history || plan == FG_BYPASS;
            if (pending.reset) ++counts.resets;
            bool need = settings.mode == Mode::double_rate || plan == FG_INSERT;
            if (settings.mode == Mode::adaptive && (f.span == 1 || f.span == 2) && !pending.reset) {
                planned_pair = f.span == 2;
                need = planned_pair || retry;
            }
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
        // 上一对未能提交时最多顺延一帧。复用现有忙碌判断，不等待下一张交换链图像。
        retry = planned_pair && !generated;
        history = real && pending.capture;
        if (!history) invalidate();
        return true;
    }
};
} // namespace xc
