// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <atomic>
#include <chrono>
#include <cstdint>

namespace xc::flow {
inline uint64_t now() {
    return std::chrono::duration_cast<std::chrono::microseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}
// 记录归属提交的时间和尺寸。GPU 查询在同一槽下一次使用时才返回。
struct Sample {
    uint64_t serial{},begin{},extent{};
    uint32_t replay{},draws{},cuts{},early{},saved{},barriers{};
};
struct Window {
    unsigned n{},cuts{},early{},saved{},barriers{};
    uint64_t gpu{},replay{},draws{},extent{},first{},last{};
    bool take(const Sample& s,uint64_t us) {
        if (!s.serial || !s.extent || !us || !s.replay || s.draws<150 ||
            us>80000 || s.replay>80000) { *this={}; return false; }
        if (n==30 || extent!=s.extent || last>=s.serial) *this={};
        if (!n) first=s.serial;
        last=s.serial; extent=s.extent;
        gpu+=us; replay+=s.replay; draws+=s.draws;
        cuts+=s.cuts; early+=s.early; saved+=s.saved; barriers+=s.barriers;
        return ++n==30;
    }
};
// 由渲染线程更新，独立于文本日志。游戏提交线程只发布本次实际等待。
inline Window history,latest;
inline Sample* current{};
inline std::atomic<uint32_t> wait_us{};
inline uint64_t published{};
inline bool collect(const Sample& s,uint64_t us) {
    if (!history.take(s,us)) return false;
    latest=history;
    published=now();
    return true;
}
}

namespace xc::flow {
// 每个槽位只有一个活动缓冲，最多两次切换。池复位后原地轮转，不丢失句柄。
template<class Handle> struct Parts {
    static constexpr unsigned limit=2;
    Handle spare[limit]{};
    unsigned used{};
    template<class Allocate,class Begin>
    Handle prepare(Allocate alloc,Begin begin) {
        if (used==limit) return {};
        auto& next=spare[used];
        if (!next) next=alloc();
        return next && begin(next) ? next : Handle{};
    }
    void commit(Handle previous) { spare[used++]=previous; }
    void reset() { used=0; }
};
}
