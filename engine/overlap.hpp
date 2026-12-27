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
// 以一个原子快照跨线程发布同一档的时间戳、分辨率和 GPU 耗时，过期后自动回退。
struct Budget {
    std::atomic<uint64_t> data{};
    void update(uint64_t extent,uint64_t us,uint32_t ms) {
        const auto h=uint32_t(extent);
        if (!h || h>4096 || (extent>>32)*9!=uint64_t(h)*16) return;
        data.store((uint64_t(ms)<<32)|(uint64_t(h)<<16)|(us>65535?65535:us),std::memory_order_relaxed);
    }
    unsigned cost(unsigned h,uint32_t ms) const {
        const auto v=data.load(std::memory_order_relaxed);
        if (uint16_t(v>>16)!=h || ms-uint32_t(v>>32)>=1500) return 0;
        return uint16_t(v);
    }
};
inline Budget budget;
inline std::atomic<uint64_t> pressure_until{};
inline bool collect(const Sample& s,uint64_t us) {
    if (!history.take(s,us)) return false;
    latest=history;
    published=now();
    const bool heavy=latest.draws/latest.n>=1600 && latest.replay/latest.n>=12000;
    pressure_until.store(heavy ? published+1250000 : 0,std::memory_order_relaxed);
    budget.update(latest.extent,latest.gpu/latest.n,uint32_t(published/1000));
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

namespace xc::flow {
// 玩家设置的上限不变。GPU 已有充分余量而游戏线程也几乎不等时，继续降档只会损失清晰度。
inline int down(double fps,unsigned gpu,unsigned wait) {
    const int step=fps<42 ? 3 : fps<50 ? 2 : 1;
    if (!gpu) return step;
    if (gpu<9500 && wait<700) return 0;
    if (gpu>=17000 && fps<53 && step<2) return 2;
    return gpu<13200 && wait<2000 ? 1 : step;
}
inline bool room(unsigned gpu,int h,int next) {
    // 按像素开销上界保留余量，过期或无测量则走原来的稳定帧窗口。
    return !gpu || uint64_t(gpu)*next*next <= 16000ull*h*h;
}
}

namespace xc::flow {
// 渲染线程忙时给它让出 CPU。只收窄推测任务的并发，明确请求的管线始终可以抢先。
inline bool defer(unsigned busy,bool urgent,uint64_t until,uint64_t t) {
    return busy && !urgent && t<until;
}
inline bool defer(unsigned busy,bool urgent) {
    return busy && !urgent && defer(busy,urgent,pressure_until.load(std::memory_order_relaxed),now());
}
}
