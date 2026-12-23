// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <atomic>
#include <chrono>
#include <cstdint>
namespace xc::ps5 {
// 0 只做空间采样，1 内置 TAAU，2 FidelityFX。初始化发生在创建设备前。
inline std::atomic<int> temporal_mode{1}, anti_ghost{2}, temporal_active{-1};
inline std::atomic<bool> temporal_dirty{false};
inline std::atomic<unsigned> vamm_mib{},dmem_failures{};
// 来宾提交达到 6 GiB 是本机的保守回收阈值，不等同于 PS5 总显存。
// 刚启动时保留预热成果，短暂切换也保留上下文。分配失败时优先释放闲置上下文。
struct IdleFsr {
    bool used=false,released=false;
    unsigned inactive=0,last_failures=0;
    bool release(int mode,unsigned mib,unsigned failures) {
        if (mode==2) { used=true; released=false; inactive=0; return false; }
        if (released) return false;
        if (inactive<180) ++inactive;
        if (failures==last_failures && (!used || mib<6144 || inactive<180)) return false;
        last_failures=failures;
        released=true;
        return true;
    }
};
inline std::atomic<std::int64_t> spatial_last_ms{-2000};
inline std::int64_t clock_ms() {
    using namespace std::chrono;
    return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}
inline void select_temporal(int mode,int level) {
    temporal_mode=mode>=0 && mode<=2?mode:1;
    anti_ghost=level>=0 && level<=3?level:2;
    temporal_dirty=true;
}
// 仅显式启用诊断时由渲染线程调用，不写回配置。用与菜单相同的切换入口。
inline void probe_temporal() {
    static unsigned count=0;
    static const int initial=temporal_mode.load();
    if (count>=900) return;
    switch (++count) {
        case 180: case 630: select_temporal(2,anti_ghost); break;
        case 450: select_temporal(0,anti_ghost); break;
        case 900: select_temporal(initial,anti_ghost); break;
    }
}
}
