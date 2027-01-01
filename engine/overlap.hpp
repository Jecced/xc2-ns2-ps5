// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <atomic>
#include <chrono>
#include <cstdint>
#include <algorithm>

namespace xc::flow {
inline uint64_t now() {
    return std::chrono::duration_cast<std::chrono::microseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}
// 记录归属提交的时间和尺寸。GPU 查询在同一槽下一次使用时才返回。
inline constexpr unsigned maxCuts=6;
// 固定间隔按需抽样计时，单独限制命令缓冲池的增长。
inline constexpr unsigned fixedLimit=16;
inline constexpr int defaultInterval=400;
// 动态偏移是 32 位，超大偏移和整段绑定保留静态基址。
inline constexpr unsigned dynamicLimit=16;
inline constexpr uint32_t dynamicOffset(uint64_t offset,uint64_t range) {
    return offset<=UINT32_MAX && range!=UINT64_MAX ? uint32_t(offset) : 0u;
}
// Vulkan 要求按 binding 编号递增，反射列表本身可能按阶段排列。
template<class List> unsigned offsetSlot(const List& bindings,unsigned binding,unsigned type) {
    unsigned rank=0;
    for (const auto& b:bindings) rank+=b.binding<binding && unsigned(b.descriptorType)==type;
    return rank;
}
inline constexpr bool fixedReady(int64_t interval,uint64_t since,unsigned cuts,unsigned cap) {
    return interval>0 && since>=uint64_t(interval) && cuts<std::min(cap,fixedLimit);
}
struct SplitCost {
    uint64_t wait{},submit{},gap{},overlap{};
    unsigned measured{},tracked{},edges{};
    uint64_t tailWait{},tailSubmit{};
    unsigned batches{},records{},slow{};
    void tail(unsigned count,uint64_t lockNs,uint64_t driverNs) {
        ++batches; records+=count;
        tailWait+=lockNs; tailSubmit+=driverNs;
        slow+=driverNs>=1000000;
    }
    void boundaries(const uint64_t* pairs,unsigned n,double ns) {
        if (!n || n>fixedLimit || !(ns>0)) return;
        double pos=0,neg=0;
        for (unsigned i=0;i<n;++i) {
            const auto a=pairs[2*i],b=pairs[2*i+1];
            if (b>=a) pos+=double(b-a)*ns;
            else neg+=double(a-b)*ns;
        }
        // 回绕或超长停顿不作为有效的间隙读数。
        if (!(pos+neg<1000000000.)) return;
        gap=uint64_t(pos+.5); overlap=uint64_t(neg+.5);
        measured=1; edges=n;
    }
    void add(const SplitCost& c) {
        wait+=c.wait; submit+=c.submit; gap+=c.gap; overlap+=c.overlap;
        measured+=c.measured; tracked+=c.tracked; edges+=c.edges;
        tailWait+=c.tailWait; tailSubmit+=c.tailSubmit;
        batches+=c.batches; records+=c.records; slow+=c.slow;
    }
};
struct Policy {
    int64_t interval{};
    bool tracked{},guarded{};
    unsigned phase{};
    unsigned cap=fixedLimit;
    int64_t first{};
    int64_t step(unsigned cuts) const {
        return !cuts && first>0 && interval>0 ? first : interval;
    }
};
inline bool keepWrites(bool enabled,bool pass,bool tracked,bool pending,bool transfer,bool mirror) {
    return enabled && pass && tracked && pending && !transfer && !mirror;
}
struct Sample {
    uint64_t serial{},begin{},extent{};
    uint32_t replay{},draws{},cuts{},early{},saved{},barriers{};
    unsigned edges[fixedLimit]{};
    uint64_t queuedUntil{};
    bool adaptive{};
    uint32_t queryWaits{},otherWaits{},largest{};
    uint32_t continued[3]{},reported[3]{},discarded[3]{};
    Policy policy{};
    SplitCost cost{};
    bool probe{},keep{};
};
struct Window {
    unsigned n{},cuts{},early{},saved{},barriers{};
    uint64_t gpu{},replay{},draws{},extent{},first{},last{};
    SplitCost cost{};
    unsigned phase{};
    bool take(const Sample& s,uint64_t us) {
        if (!s.serial || !s.extent || !us || !s.replay || s.draws<150 ||
            us>80000 || s.replay>80000) { *this={}; return false; }
        if (n==30 || extent!=s.extent || last>=s.serial || phase!=s.policy.phase) *this={};
        phase=s.policy.phase; cost.add(s.cost);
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
// 每个槽位只有一个活动缓冲。池复位后原地轮转，不丢失句柄。
template<class Handle> struct Parts {
    static constexpr unsigned limit=fixedLimit;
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

// 仅渲染线程使用。槽回收时按绘制位置更新耗时估计，不读取正在执行的查询。
struct Planner {
    static constexpr unsigned width=64, count=256;
    float cost[count]{};
    uint64_t extent{},last{},updated{};
    bool enabled{};
    void observe(const Window& w,uint64_t t) {
        if (w.n!=30 || !w.extent) { *this={}; return; }
        if (extent!=w.extent || t-updated>=1500000 || w.last<=last) *this={};
        extent=w.extent; last=w.last; updated=t;
        const auto gpu=w.gpu/w.n, cpu=w.replay/w.n;
        enabled=w.draws/w.n>=1600 && gpu>=(enabled?12500u:13500u) &&
            cpu>=4000 && cpu<=(enabled?16500u:15500u);
    }
    bool ready(const Sample& s,uint64_t t) const {
        return enabled && s.extent==extent && t-updated<1500000;
    }
    unsigned estimate(unsigned from,unsigned end,const Window& w) const {
        if (!w.draws || end>count*width) return 0;
        float total=0;
        for (unsigned i=from;i<end;) {
            const auto bin=i/width, next=std::min(end,(bin+1)*width);
            total+=(next-i)*(cost[bin]>0 ? cost[bin] : float(w.gpu)/w.draws);
            i=next;
        }
        return unsigned(total);
    }
    // 返回建议的最少绘制数，零代表这次边界继续录制。首段也必须值得提交。
    unsigned decide(const Window& w,const Sample& s,uint64_t t) const {
        if (!ready(s,t) || s.cuts>=maxCuts || !w.n ||
            s.draws>=w.draws/w.n*9/10 || s.queuedUntil>t+1500) return 0;
        const unsigned from=s.cuts?s.edges[s.cuts-1]:0;
        if (s.draws<from+64 || estimate(from,s.draws,w)<650) return 0;
        return 64;
    }
    void submitted(Sample& s,const Window& w,uint64_t t) const {
        const unsigned from=s.cuts?s.edges[s.cuts-1]:0;
        s.queuedUntil=std::max(t,s.queuedUntil)+estimate(from,s.draws,w);
        s.edges[s.cuts]=s.draws;
    }
    void learn(const Sample& s,const uint64_t* stamps,double ns) {
        if (!s.adaptive || !s.cuts || s.cuts>maxCuts || s.extent!=extent ||
            !s.draws || s.draws>width*count || s.replay>80000 || !(ns>0)) return;
        for (unsigned j=0;j<=s.cuts;++j) {
            const unsigned a=j?s.edges[j-1]:0, b=j<s.cuts?s.edges[j]:s.draws;
            if (b<=a || b>s.draws || stamps[2*j+1]<=stamps[2*j]) continue;
            const double us=(stamps[2*j+1]-stamps[2*j])*ns/1000.;
            if (!(us<=80000)) continue;
            const float each=std::min(64.f,float(us/(b-a)));
            for (unsigned i=a;i<b;) {
                const auto bin=i/width, next=std::min(b,(bin+1)*width);
                float& c=cost[bin];
                c=c>0 ? c+(each-c)*(.35f*(next-i)/width) : each;
                i=next;
            }
        }
    }
};
inline Planner planner;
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
