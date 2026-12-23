// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <atomic>
namespace xc::ps5 {
// 0 只做空间采样，1 内置 TAAU，2 FidelityFX。初始化发生在创建设备前。
inline std::atomic<int> temporal_mode{1}, anti_ghost{2}, temporal_active{-1};
inline std::atomic<bool> temporal_dirty{false};
inline void select_temporal(int mode,int level) {
    temporal_mode=mode>=0 && mode<=2?mode:1;
    anti_ghost=level>=0 && level<=3?level:2;
    temporal_dirty=true;
}
}
