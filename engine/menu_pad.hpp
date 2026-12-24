// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <atomic>
#include <cstdint>

namespace xc::ps5 {
// HID 只提交操作，渲染线程负责菜单可见性和配置写入。
inline std::atomic<bool> open_requested{};
inline std::atomic<unsigned> nav_requests{};
// 保留旧配置、PS 图标叉键确认、PS 图标圆圈确认、任天堂原图标。
inline std::atomic<int> layout{};
template<class Config>
void apply_layout(Config& c,int choice) {
    if (choice<1 || choice>3) return;
    c.label_abxy=false;
    c.prompt_style=choice==3?0:2;
    c.prompt_confirm=choice==1?0:1;
}

struct PadKeys {
    uint64_t minus,plus,l,r,a,b;
};
struct MenuPad {
    uint64_t start{}, tap_until{}, block{};
    bool touching{}, consumed{};
    struct Output { uint64_t game, menu; bool open, navigation; };

    // 仅用手柄物理输入识别手势，键盘映射、自动补键和游戏面键布局不参与。
    Output poll(PadKeys k,uint64_t raw,unsigned face,uint64_t ms,bool connected,bool blocked) {
        if (!connected) { *this={}; return {}; }
        const bool touch=raw&k.minus;
        const auto shoulders=raw&(k.l|k.r);
        bool open=false, navigation=false;
        if (touch && !touching) {
            start=ms;
            consumed=false;
            tap_until=0;
        }
        if (blocked) {
            consumed=true;
            tap_until=0;
            block=raw;
        } else if (touch && !consumed) {
            if ((raw&k.plus) || shoulders==(k.l|k.r)) {
                consumed=true; // 有歧义的组合不打开菜单，也不切换导航。
            } else if (shoulders) {
                navigation=consumed=true;
                block|=shoulders;
            } else if (ms-start>=650) {
                open=consumed=true;
                block|=raw;
            }
        }
        if (!touch && touching && !consumed) tap_until=ms+55;
        touching=touch;
        block&=raw;
        uint64_t game=raw & ~(block|k.minus);
        if (ms<tap_until) game|=k.minus;
        uint64_t menu=raw&~(k.a|k.b|k.minus);
        if (face&1) menu|=k.a;
        if (face&2) menu|=k.b;
        return {game,menu,open,navigation};
    }
};
}
