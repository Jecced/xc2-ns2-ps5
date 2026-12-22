// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <atomic>
namespace xc::ps5 {
inline std::atomic<bool> game_paused{false}, want_scene{false};
inline bool ui_paused=false, split_hud=true;
struct History {
    bool valid=false, clean=false;
    void pause() { valid=false; }
    bool update(bool has_scene) {
        bool cut=!valid || clean!=has_scene;
        clean=has_scene;
        valid=true;
        return cut;
    }
};
}
