// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <atomic>
#include <cstdint>

namespace xc::ps5 {
inline std::atomic<bool> hold_menu{true};
inline std::atomic<bool> pad_seen{};
inline std::atomic<unsigned> hold_progress{};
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
    uint64_t start{}, tap_until{}, block{}, chord_until{};
    bool touching{}, defer{}, consumed{}, holding_chord{};
    struct Output { uint64_t game, menu; };

    // HID 每 5 ms 采样，菜单在另一线程取最近值。长按复用原有组合键，
    // 保持到主线程确认或超时。短按松开时向游戏发送一次足够长的 Minus。
    Output poll(PadKeys k, uint64_t raw, unsigned face, uint64_t ms,
                bool connected, bool blocked, bool enabled) {
        if (!connected) { *this={}; hold_progress=0; return {}; }
        if (!pad_seen.load()) pad_seen=true;
        bool touch=raw&k.minus;
        if (touch && !touching) {
            start=ms;
            defer=enabled && !blocked;
            consumed=blocked;
            tap_until=0;
        }
        const auto both=k.minus|k.plus, shoulders=k.l|k.r|k.plus;
        const bool combo=(raw&both)==both || (raw&shoulders)==shoulders;
        if (combo || blocked) { consumed=true; tap_until=0; }
        if (touch && defer && !consumed && ms-start>=650) {
            consumed=true;
            holding_chord=true;
            chord_until=ms+120;
        }
        if (!touch && (blocked || ms>=chord_until)) holding_chord=false;
        if (touch && defer && !consumed) hold_progress=unsigned(ms-start)+1;
        else if (hold_progress.load()) hold_progress=0;
        if (!touch && touching && defer && !consumed) tap_until=ms+55;
        touching=touch;
        if (blocked || combo || holding_chord) block=raw;
        block&=raw;
        uint64_t game=raw & ~block;
        if (touch && defer) game&=~k.minus;
        if (ms<tap_until) game|=k.minus;

        // 面键来自物理位置，不受战斗中 A/B 对调影响。抬起前屏蔽已消费的键。
        uint64_t menu=raw&~(k.a|k.b);
        if (face&1) menu|=k.a;
        if (face&2) menu|=k.b;
        if (holding_chord) menu|=both;
        return {game,menu};
    }
};
}
