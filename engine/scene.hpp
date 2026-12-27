// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <atomic>
#include <cmath>
#include <cstdint>
namespace xc::ps5 {
inline std::atomic<bool> game_paused{false}, want_scene{false};
inline std::atomic<bool> ui_paused{false};
inline bool split_hud=true;
// 由同一渲染线程读取导航设置、处理菜单和绘制地标。
inline bool landmark_hint=false;
inline bool nav_banner=false;
// 1 只显示标记，2 同时显示场景路线。开关状态独立保存。
inline std::atomic<int> nav_mode{1};
inline bool route_available=false;
inline std::atomic<bool> reset_requested{}, in_event{};
inline bool separate_hud(bool configured,bool paused,bool event) {
    return configured && !paused && !event;
}
// 时域重建发生在帧生成之前，两处不能共用一个消费即清零的标志。
inline std::atomic<bool> temporal_cut{};
inline std::atomic<uint64_t> coverage_scene{1};
inline void scene_cut() {
    coverage_scene.fetch_add(1,std::memory_order_relaxed);
    temporal_cut=true;
    reset_requested=true;
}
inline void note_scene(bool paused,bool event) {
    bool changed=game_paused.exchange(paused)!=paused;
    if (in_event.exchange(event)!=event || changed) scene_cut();
}
struct Camera {
    float x{},y{},z{};
    // 仅在本次启动首次收到有效透视矩阵后锁存。后续无相机的过场仍可正常合成。
    bool valid{},turned{},cut{},seen_view{};
    bool jump(const float* vp) {
        turned=cut=false;
        if (!vp) { valid=false; return false; }
        // 列主序透视矩阵的第四行给出观察方向，忽略位移、视场和抖动。
        float a=vp[3],b=vp[7],c=vp[11],len=std::sqrt(a*a+b*b+c*c);
        if (!(len>0.95f && len<1.05f)) { valid=false; return false; }
        cut=valid && (a*x+b*y+c*z)<0.70710678f*len;
        // 用单位向量差检测约 0.01 度以上的旋转，避免接近 1 的点积舍入误差。
        float dx=a/len-x,dy=b/len-y,dz=c/len-z;
        turned=valid && !cut && dx*dx+dy*dy+dz*dz>3.04617e-8f;
        x=a/len; y=b/len; z=c/len; seen_view=valid=true;
        return cut;
    }
};
struct History {
    uint64_t window{},render{};
    bool valid=false, clean=false;
    void pause() { valid=false; }
    bool update(bool has_scene,uint64_t src=0,uint64_t internal=0) {
        bool cut=reset_requested.exchange(false) || !valid || clean!=has_scene ||
                 window!=src || render!=internal;
        window=src;
        render=internal;
        clean=has_scene;
        valid=true;
        return cut;
    }
};
}
