// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <atomic>
#include <cstdint>
namespace xc::ps5 {
inline std::atomic<bool> game_paused{false}, want_scene{false};
inline bool ui_paused=false, split_hud=true;
inline std::atomic<bool> reset_requested{}, in_event{};
inline void note_scene(bool paused,bool event) {
    bool changed=game_paused.exchange(paused)!=paused;
    if (in_event.exchange(event)!=event || changed) reset_requested=true;
}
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
