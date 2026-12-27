// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "overlap.hpp"
#include <atomic>
#include <cstdint>

namespace xc::ps5 {
// 1800p 和原生 4K 共用 4K 基准，动态档和固定 1440p 共用 1440p 基准。
struct Resolution { int cls,w,h; };
inline constexpr Resolution resolutions[]={{2,2560,1440},{1,3200,1800},{1,3840,2160},{0,0,0}};
inline constexpr int automatic=3,dynamic_60=4;

// 只改变主视图输入。保持 16:9、4 像素对齐和固定的 1440p 合成目标。
struct DynamicResolution {
    static constexpr int heights[]={720,828,936,1080,1224,1332,1440};
    static constexpr int top=sizeof(heights)/sizeof(*heights)-1;
    static constexpr int width(int h) { return h/9*16; }
    // 菜单只发布已保存的最后一次选择。计时窗口只由渲染线程调整，游戏线程只收目标高度。
    std::atomic<int> pending{-1},target{-1};
    std::atomic<bool> supported{true},at60{true};
    std::atomic<int> request{};
    int level=top,stable{},slow{},settle{},backoff{};
    uint64_t start{},last{};
    unsigned frames{};
    uint64_t waiting{};
    void clear_window() {
        waiting=start=last=frames=0;
        stable=slow=0;
    }
    bool apply_menu(bool ready) {
        if (!ready || pending.load(std::memory_order_acquire)<0) return false;
        const int index=pending.exchange(-1);
        if (index<0 || index>dynamic_60 || !supported.load()) return false;
        clear_window();
        level=top;
        settle=backoff=0;
        const int h=resolutions[index==dynamic_60?0:index].h;
        request.store(index==dynamic_60 && at60.load()?h:0,std::memory_order_release);
        target.store(h,std::memory_order_release);
        return true;
    }
    void frame(uint64_t now,bool playable,uint64_t extent) {
        if (!request.load(std::memory_order_relaxed)) return;
        const int h=heights[level];
        if (!playable || int(extent>>32)!=width(h) || int(uint32_t(extent))!=h) {
            clear_window();
            return;
        }
        // 只数真实帧。读盘、切桌面或长帧中断采样，避免一次停顿把画质拉到底。
        if (!last || now<=last || now-last>80000000) {
            clear_window();
            start=last=now;
            return;
        }
        last=now;
        ++frames;
        waiting+=flow::wait_us.load(std::memory_order_relaxed);
        const auto dt=now-start;
        if (dt<480000000) return;
        const double fps=frames*1e9/dt;
        const unsigned avgWait=unsigned(waiting/frames);
        const unsigned gpu=flow::budget.cost(h,uint32_t(flow::now()/1000));
        start=now; frames=0; waiting=0;
        if (settle) { --settle; return; }
        if (backoff) --backoff;
        if (fps<58.5) {
            stable=0;
            if (!level || (++slow<2 && fps>=51)) return;
            const int step=flow::down(fps,gpu,avgWait);
            if (!step) { slow=0; return; }
            level=level>step ? level-step : 0;
            if (backoff) backoff=48;
        } else {
            slow=0;
            if (fps<59.5 || level==top) { stable=0; return; }
            if (!flow::room(gpu,h,heights[level+1])) { stable=0; return; }
            if (++stable<9 || backoff>0) return;
            ++level;
            // 刚升档又掉帧时，延长下次试探时间。
            backoff=6;
        }
        stable=slow=0;
        settle=1;
        request.store(heights[level],std::memory_order_release);
        target.store(heights[level],std::memory_order_release);
    }
};
inline DynamicResolution dynamic_resolution;
}
