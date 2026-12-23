// SPDX-License-Identifier: GPL-3.0-or-later
#include "../engine/menu_pad.hpp"
#include <cassert>

int main() {
    using namespace xc::ps5;
    struct Config { bool label_abxy; int prompt_style,prompt_confirm; };
    Config cfg{true,4,0};
    apply_layout(cfg,0);
    assert(cfg.label_abxy && cfg.prompt_style==4);
    apply_layout(cfg,1);
    assert(!cfg.label_abxy && cfg.prompt_style==2 && !cfg.prompt_confirm);
    apply_layout(cfg,2);
    assert(!cfg.label_abxy && cfg.prompt_style==2 && cfg.prompt_confirm==1);
    apply_layout(cfg,3);
    assert(!cfg.label_abxy && cfg.prompt_style==0 && cfg.prompt_confirm==1);
    constexpr PadKeys k{1,2,4,8,16,32};
    MenuPad p;
    auto tick=[&](uint64_t t, uint64_t raw, bool blocked=false, unsigned face=0) {
        return p.poll(k,raw,face,t,true,blocked,true);
    };
    assert(!tick(0,1).game && !tick(649,1).game);
    assert(!p.holding_chord && !p.consumed);
    assert(tick(650,0).game==1 && tick(690,0).game==1 && !tick(705,0).game);
    assert(tick(800,1).menu==1);
    auto held=tick(1450,1);
    assert(!held.game && held.menu==3);
    assert(p.holding_chord && p.consumed);
    assert(tick(1455,0).menu==3 && !tick(1460,0,true).menu);
    assert(!tick(1470,0).game);
    assert(!tick(1500,1).game && !tick(1550,3).game && !tick(1580,2).game);
    assert(!tick(1600,0).game && tick(1605,2).game==2);
    assert(!tick(1700,14).game && !tick(1710,12).game);
    auto cross=tick(1800,32,false,1);
    assert(cross.menu==16 && cross.game==32);
    auto circle=tick(1820,16,true,2);
    assert(circle.menu==32 && !circle.game);
    assert(!tick(1840,16,false,2).game);
    assert(!tick(1900,1).game);
    assert(!p.poll(k,0,0,1910,false,false,true).game);
    assert(!tick(1950,0).game);
    assert(p.poll(k,1,0,2010,true,false,false).game==1);
    assert(p.poll(k,1,0,2710,true,false,false).menu==1);
    assert(!tick(2750,0).game);
}
