// SPDX-License-Identifier: GPL-3.0-or-later
#include "../engine/menu_pad.hpp"
#include <cassert>
#include <initializer_list>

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
        return p.poll(k,raw,face,t,true,blocked);
    };
    assert(!tick(0,1).game && !tick(649,1).game);
    assert(!p.consumed);
    assert(tick(650,0).game==1 && tick(690,0).game==1 && !tick(705,0).game);
    assert(!tick(800,1).open);
    auto held=tick(1450,1);
    assert(!held.game && held.open && !held.navigation);
    assert(!tick(1500,1).open && !tick(1550,0).game);
    for (uint64_t shoulder:{k.l,k.r}) {
        for (auto first:{k.minus,shoulder,uint64_t(0)}) {
            p={};
            auto a=tick(0,first);
            assert(!a.navigation && !a.open);
            auto combo=tick(120,shoulder|k.minus);
            assert(combo.navigation && !combo.open && !combo.game);
            for (unsigned t=125;t<950;t+=5) {
                auto wait=tick(t,shoulder|k.minus);
                assert(!wait.game && !wait.navigation && !wait.open);
            }
            assert(!tick(960,first).game);
            assert(!tick(965,0).game);
            assert(tick(970,shoulder|k.minus).navigation);
            assert(!tick(975,0).game);
        }
    }
    for (uint64_t mask:{k.l|k.r|k.plus,k.plus|k.minus,k.l|k.r|k.minus}) {
        for (uint64_t t:{0,100,650,750}) {
            auto a=tick(t,mask);
            assert(!a.open && !a.navigation);
        }
        assert(!tick(800,0).game);
    }
    assert(!tick(900,5,true).navigation);
    assert(!tick(1600,5).open && !tick(1650,0).game);
    assert(tick(1700,2).game==2);
    auto cross=tick(1800,32,false,1);
    assert(cross.menu==16 && cross.game==32);
    auto circle=tick(1820,16,true,2);
    assert(circle.menu==32 && !circle.game);
    assert(!tick(1840,16,false,2).game);
    assert(!tick(1900,1).game);
    assert(!p.poll(k,0,0,1910,false,false).game);
    assert(!tick(1950,0).game);
}
