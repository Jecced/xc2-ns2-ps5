// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <atomic>
#include <chrono>
#include <cstdint>
namespace xc::ps5 {
// 0 只做空间采样，1 内置 TAAU，2 FidelityFX。初始化发生在创建设备前。
inline std::atomic<int> temporal_mode{1}, anti_ghost{2}, temporal_active{-1};
inline std::atomic<bool> temporal_dirty{false};
inline std::atomic<unsigned> vamm_mib{},vamm_peak_mib{},dmem_failures{};
// 仅提交路径在 VAMM 锁内更新峰值，渲染线程只读。数值不包含驱动和渲染资源。
inline void track_commit(unsigned mib) {
    vamm_mib.store(mib,std::memory_order_relaxed);
    if (mib>vamm_peak_mib.load(std::memory_order_relaxed))
        vamm_peak_mib.store(mib,std::memory_order_relaxed);
}
// 实机在 6568 MiB 时曾申请失败。切走 FSR 后回收闲置上下文，给大批量加载留出余量。
struct IdleFsr {
    bool released=false;
    unsigned inactive=0,last_failures=0;
    bool release(int mode,unsigned mib,unsigned failures) {
        if (mode==2) { released=false; inactive=0; return false; }
        if (released) return false;
        if (inactive<180) ++inactive;
        if (failures==last_failures && mib<6272 && (mib<5888 || inactive<180)) return false;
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
#ifdef XC_DEVTOOLS
// 仅显式启用诊断时由渲染线程调用，不写回配置。用与菜单相同的切换入口。
inline void probe_temporal() {
    static unsigned count=0;
    static const int initial=temporal_mode.load();
    if (count>=2100) return;
    switch (++count) {
        case 180: case 630: case 1740: select_temporal(2,anti_ghost); break;
        case 450: select_temporal(0,anti_ghost); break;
        case 900: case 2100: select_temporal(initial,anti_ghost); break;
    }
}
#endif
}
