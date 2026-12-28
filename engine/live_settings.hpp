// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <atomic>

namespace xc::ps5 {
// 菜单写入成功后才发布。未操作的项目继续使用各模块的启动值。
struct LiveSettings {
    std::atomic<int> detail{-1},ahead{-1},rate{-1},language{-1};
    static constexpr int fps(int i) { return i==0?30:i==1?60:0; }
    // 默认档复用玩家显式写入的刷新间隔。若启动时由程序补齐，按原版默认档重新计算。
    int default_interval=0;
    double interval(int requested) const { return requested>0?requested:default_interval; }
    int lead(int boot) const {
        const int n=ahead.load(std::memory_order_acquire);
        return n<0?boot:n;
    }
    bool logging(bool boot) const {
        const int n=detail.load(std::memory_order_acquire);
        return n<0?boot:n!=0;
    }
};
inline LiveSettings live_settings;
inline constexpr const char* game_languages[]={"auto","es-419","es","en-US","en-GB","fr","de","it","ja","ko","zh-Hans","zh-Hant"};
}
