// SPDX-License-Identifier: GPL-3.0-or-later
#include <xc/pacing.hpp>
#include "../engine/scene.hpp"
#include <cassert>
#include <cstdio>
#include <initializer_list>
using namespace xc;

int main() {
    ps5::History history;
    assert(history.update(true) && !history.update(true));
    history.pause();
    assert(history.update(true) && history.update(false) && !history.update(false));
    constexpr Size full{2560,1440}, small{2048,1152};
    unsigned resets=0;
    for (unsigned i=0;i<120;i++) {
        if (history.update(true,2160,(i/10)%2?1152:1440)) ++resets;
    }
    assert(resets==12);
    ps5::note_scene(false,true);
    assert(history.update(true,2160,1152) && !history.update(true,2160,1152));
    ps5::note_scene(false,false);
    assert(history.update(true,2160,1152) && history.update(true,1440,1152));
    Settings s{Method::mihawk, Mode::adaptive, full};
    assert(fg_output_period(119.88) == fg_output_period(59.94));
    assert(fg_output_period(60) == 16666667);
    for (unsigned fps : {30u, 47u, 55u, 57u, 59u, 60u}) {
        Pacer p;
        assert(p.configure(s));
        for (unsigned i=0; i<=fps*10; ++i) {
            Decision d{};
            assert(p.begin({1+1000000000ULL*i/fps, full},d));
            assert(d.capture && d.reset == (i==0));
            assert(p.finish(true,d.generate,d.generate ? 4000000 : 0));
        }
        auto t=p.stats();
        assert(t.real==fps*10+1 && t.out()==601);
        printf("%u real/s -> %llu generated in 10 s\n",fps,(unsigned long long)t.gen);
    }
    Pacer p;
    Decision d{};
    assert(p.begin({1,full},d) && !d.capture);
    assert(!p.configure(s) && !p.begin({2,full},d));
    assert(!p.finish(true,true) && p.finish(true,false));
    assert(p.configure(s));
    uint64_t now=1;
    auto step=[&](Size size, unsigned q=0, bool cut=false, bool rep=false) {
        now+=33333333;
        assert(p.begin({now,size,q,false,cut,rep},d));
    };
    step(full); assert(d.reset && !d.generate); p.finish(true,false);
    step(full,2); assert(!d.generate); p.finish(true,false);
    step(full); assert(d.generate); p.finish(true,false);
    step(full); assert(d.generate); p.finish(true,true,16666666);
    // 固定 30 帧时等待与原始周期重叠，应继续补帧。
    step(full); assert(d.generate); p.finish(true,true);
    FgAdaptive clock{};
    fg_adaptive_step(&clock,1,16666667);
    fg_adaptive_step(&clock,16666668,16666667);
    clock.pair_wait=12000000;
    assert(fg_adaptive_step(&clock,45333335,16666667)==FG_HISTORY && clock.debt==0);
    step(small); assert(d.reset && !d.generate); p.finish(true,false);
    step(full); assert(d.reset && !d.generate); p.finish(true,false);
    step(full,0,true); assert(d.reset); p.finish(true,false);
    now+=1000000000;
    step(full); assert(d.reset); p.finish(true,false);
    step(full,0,false,true); assert(!d.capture); p.finish(true,false);
    assert(p.stats().rep==1 && p.stats().deferred==2);
    s.mode=Mode::double_rate;
    s.low_latency=false;
    assert(p.configure(s));
    step(full); assert(d.reset); p.finish(true,false);
    step(full,2); assert(d.generate); p.finish(true,true);
    step(full,3); assert(!d.generate); p.finish(false,false);
    step(full); assert(d.reset); p.finish(true,false);
    assert(!p.finish(true,false));
}
