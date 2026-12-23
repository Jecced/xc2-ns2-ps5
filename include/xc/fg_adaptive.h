// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <stdint.h>
#include <stdbool.h>

// 固定倍频保持旧行为。自适应模式的真实帧始终沿用游戏限速器。
// 游戏中始终采集无 HUD 历史。用真实帧的时间戳对齐最近的输出刷新点。
typedef enum { FG_FIXED, FG_BYPASS, FG_HISTORY, FG_INSERT } FgPlan;
typedef struct {
    uint64_t last;
    int64_t period, debt, baseline;
    uint64_t pair_wait;
} FgAdaptive;

static inline void fg_adaptive_reset(FgAdaptive *a) {
    a->last = a->pair_wait = 0;
    a->period = a->debt = a->baseline = 0;
}

// 59.94 Hz 时按实际周期，119.88 Hz 时取两个刷新周期，不把 60 帧上限改成 120。
static inline int64_t fg_output_period(double hz) {
    if (hz >= 119.0 && hz <= 121.0) hz *= 0.5;
    if (!(hz >= 24.0 && hz <= 60.0)) hz = 60.0;
    return (int64_t)(1000000000.0 / hz + 0.5);
}

// 只有补帧已提交才扣一个周期。队列满或拿不到交换链图像时，最多留一个缺口。
static inline void fg_adaptive_submitted(FgAdaptive *a) {
    a->debt -= a->period;
}

static inline void fg_adaptive_defer(FgAdaptive *a) {
    if (a->debt > a->period) a->debt = a->period;
}

// 队列长度含驱动正在处理的那一帧。允许一张普通帧在途，但不叠加两对补帧。
static inline bool fg_adaptive_busy(unsigned queued, bool paired, bool low_latency) {
    return paired || queued >= (low_latency ? 2u : 3u);
}

static inline FgPlan fg_adaptive_step(FgAdaptive *a, uint64_t now, int64_t period) {
    uint64_t prev = a->last;
    uint64_t wait = a->pair_wait;
    a->pair_wait = 0;
    a->last = now;
    if (!prev || a->period != period) {
        a->period = period;
        a->baseline = 0;
        a->debt = 0;
        return FG_HISTORY;
    }
    if (now <= prev || now - prev > (uint64_t)(period * 5 / 2)) {
        // 加载或时间戳异常时不跨越停顿插帧。下一帧立即恢复采样。
        a->baseline = a->debt = 0;
        return FG_BYPASS;
    }
    int64_t dt = (int64_t)(now - prev);
    int64_t delta = dt - period;
    // 生成图的提交可能完全落在限帧器的空隙内。只有比正常帧额外延长的部分才抵扣。
    if (wait >= 1000000 && a->baseline > 0) {
        int64_t extra = dt - (a->baseline > period ? a->baseline : period);
        if (extra > 0) delta -= wait < (uint64_t)extra ? (int64_t)wait : extra;
    } else {
        a->baseline = dt;
    }
    a->debt += delta;
    // 常规间隔对齐最近的刷新点。长帧可以提前使用最多 1/8 周期的余量，
    // 避免错过长间隔后紧接着把一张短帧拆成两半。只用扣掉排队等待后的时间。
    int64_t half = (period + 1) / 2;
    const int64_t margin = period / 8;
    int64_t advance = delta > period/6 ? delta - period/6 : 0;
    if (advance > margin) advance = margin;
    // 提前补出的时间仍要从未来额度中扣除，不能让连续长短交替时累计多补。
    if (a->debt < -half - margin) a->debt = -half - margin;
    if (a->debt > period + half - 1) a->debt = period + half - 1;
    return a->debt >= half - advance && dt >= period ? FG_INSERT : FG_HISTORY;
}
