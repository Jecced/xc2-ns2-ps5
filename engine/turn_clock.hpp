// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdlib>

// 仅编入开发版。只有通过隔离存档检查的按键测试才设置这两个开关。
namespace xc::turn {
inline std::atomic<uint64_t> origin_ns{};
inline std::atomic<float> step{};
inline std::atomic<int32_t> stick{};
inline uint64_t ticks() {
    using namespace std::chrono;
    return duration_cast<nanoseconds>(steady_clock::now().time_since_epoch()).count();
}
inline void arm() {
    if (std::getenv("XC2_TURN_RUN")) origin_ns.store(ticks(),std::memory_order_release);
}
inline uint64_t elapsed() {
    auto o=origin_ns.load(std::memory_order_acquire);
    return o ? ticks()-o : 0;
}
// 按时间顺序记录主线程到达边界、完成限速、游戏查询步长三个时刻。
// 只在前台自动测试的有限时间窗采集。原子槽允许采样线程独立写盘。
enum class Point : uint32_t { begin=1, paced=2, step=3 };
inline std::atomic_uint32_t points[16384]{};
inline std::atomic_uint32_t cursor{};
inline void mark(Point kind) {
    auto us=elapsed()/1000;
    if (us<32000000 || us>=68000000) return;
    auto i=cursor.fetch_add(1,std::memory_order_relaxed);
    if (i<sizeof(points)/sizeof(*points))
        points[i].store((uint32_t(us)<<3)|uint32_t(kind),std::memory_order_release);
}
}
