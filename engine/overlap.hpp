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

namespace xc::flow {
// 只在完整渲染通道之间切开。固定上限控制额外提交成本。
// 尺寸变化后等同档位的统计回来。不用延迟回读的 GPU 值判断新场景。
inline bool fits(const Window& w,uint64_t extent,uint64_t age) {
    return w.n==30 && w.extent==extent && age<1500000;
}
inline unsigned cutAfter(const Window& w,const Sample& s,uint64_t age,int cap) {
    if (cap<=0 || s.cuts>=2 || int(s.cuts)>=cap || !fits(w,s.extent,age)) return 0;
    const unsigned draws=w.draws/w.n, gpu=w.gpu/w.n, cpu=w.replay/w.n;
    if (draws<1600 || gpu<5500 || cpu<4000 || cpu>24000 || s.draws>=draws*9/10) return 0;
    const bool twice=cap>=2 && draws>=3000 && gpu>=10000 && cpu>=8000;
    if (s.cuts && !twice) return 0;
    return twice ? (s.cuts ? draws/3 : draws/4) : draws*2/5;
}
}

namespace xc::flow {
// 只延后呈现队列的限流。游戏写入前的槽位保护仍在 acquire 内完成。
struct Lead {
    bool owed{};
    bool reserve(int ahead,int pending,bool eligible) {
        if (ahead!=1 || pending!=1 || owed || !eligible) return false;
        owed=true;
        return true;
    }
    bool take() { bool due=owed; owed=false; return due; }
};
inline thread_local Lead lead;
}

namespace xc::flow {
// 只跳过重复动态状态检查，保留顶点、常量、纹理和实际绘制。
struct Repeat {
    unsigned hits{},checks{},mismatch{};
    bool allowed{true};
    bool fast(bool same,bool& verify) {
        verify=false;
        if(!allowed || !same) return false;
        verify=(hits++%64)==0;
        return !verify;
    }
    void checked(bool ok) {
        ++checks;
        if (!ok) { ++mismatch; allowed=false; }
    }
};
}

namespace xc::flow {
// 分段之后首尾时间戳还包含 GPU 等下一段的空隙。只扣掉相邻段确定未重叠的区间。
inline uint64_t activeTicks(const uint64_t* ticks,unsigned count) {
    if (!count || count>3 || ticks[2*count-1]<ticks[0]) return 0;
    uint64_t sum=0,end=0;
    for(unsigned i=0;i<count;++i) {
        const auto a=ticks[2*i],b=ticks[2*i+1];
        if(b<a) return 0;
        if(b>end) { sum+=b-(a>end?a:end); end=b; }
    }
    return sum;
}
inline bool scoped(bool enabled,unsigned n,bool tracked,bool unsafe) {
    return enabled && tracked && !unsafe && n && n<=4;
}
}
