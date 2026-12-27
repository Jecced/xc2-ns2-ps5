// SPDX-License-Identifier: GPL-3.0-or-later
#include <xc/pacing.hpp>
#include "../engine/scene.hpp"
#include "../engine/cue_sync.hpp"
#include "../engine/render_budget.hpp"
#include "../engine/tone_cache.hpp"
#include "../engine/sky_probe.hpp"
#include "../engine/scene_load.hpp"
#include <cassert>
#include <cstdio>
#include <initializer_list>
using namespace xc;

int main() {
    {
        using xc::sky::can_restore;
        xc::sky::SceneLoad scene,untouched;
        assert(!scene.first_attachment(1,true));
        scene.extracted(1);
        scene.written(1);
        assert(!scene.first_attachment(1,true));
        assert(scene.first_attachment(2,true));
        assert(!scene.first_attachment(2,true) && !untouched.first_attachment(2,true));
        scene.extracted(2);
        scene.written(3);
        assert(!scene.first_attachment(3,true));
        scene.extracted(3);
        assert(!scene.first_attachment(4,false) && !scene.first_attachment(4,true));
        scene.extracted(4);
        assert(!scene.first_attachment(6,true));
        for(unsigned h:{720u,900u,1080u,1440u,1800u,2160u}) {
            const auto w=h*16/9;
            for(unsigned flags=0;flags<16;++flags)
                assert(can_restore(flags&1,flags&2,flags&4,flags&8,w,h,w,h)==(flags==15));
            assert(!can_restore(true,true,true,true,w,h,w/2,h));
            assert(!can_restore(true,true,true,true,w,h,w,h/2));
        }
        xc::sky::CleanFrame base;
        base.saved(7,3,1280,720);
        assert(!base.consume(7,3,1280,720) && base.consume(8,3,1280,720));
        assert(!base.consume(8,3,1280,720));
        base.saved(8,3,1280,720);
        assert(!base.consume(9,4,1280,720));
        base.saved(9,4,1280,720);
        assert(!base.consume(10,4,2560,1440));
        base.saved(10,4,2560,1440);
        assert(!base.consume(12,4,2560,1440));
        // 模拟局部重绘：人物与地表交替更新，未覆盖像素保留各自的底色，
        // 泛光只能影响本次合成。旧版逐帧清零会让另一半像素变黑。
        float color[2]={0.125f,0.375f},clean[2]{};
        for(unsigned f=0;f<1200;++f) {
            if(scene.first_attachment(f,true)) {
                assert(base.consume(f,8,2560,1440));
                color[0]=clean[0];color[1]=clean[1];
            }
            if(f%2) color[0]=0.125f;
            else color[1]=0.375f;
            scene.written(f);
            assert(!scene.first_attachment(f,true));
            assert(color[0]==0.125f && color[1]==0.375f);
            clean[0]=color[0];clean[1]=color[1];
            base.saved(f,8,2560,1440);
            scene.extracted(f);
            if(f<400 || f>=800) {
                assert(!scene.first_attachment(f,true));
                color[0]+=1.f;color[1]+=1.f;
                scene.written(f);
            }
        }
    }
    {
        xc::sky::Window w;
        w.tick(100,114,42);
        assert(w.selected && w.frame==1 && w.ms==14);
        w.taken=7;
        w.tick(100,117,42);
        assert(w.frame==1 && w.taken==7);
        for(unsigned i=1;i<12;++i) {
            w.tick(100,114+25*i,42+i);
            assert(w.selected && w.taken==0);
        }
        w.tick(100,414,54);
        assert(!w.selected);
        w.tick(100,4101,175);
        assert(w.selected && w.phase==1 && w.in_phase==1);
        w.tick(100,8102,330);
        assert(w.selected && w.phase==2);
        w.tick(100,12100,490);
        assert(!w.selected);
        w.tick(12500,12501,490);
        assert(w.selected && w.frame==1 && w.phase==0);
        const uint8_t sample[]={0,0x3c,0,0xc0,0,0x7c,1,0x7c};
        assert(xc::sky::half(sample)==1 && xc::sky::half(sample+2)==-2);
        assert(std::isinf(xc::sky::half(sample+4)) && std::isnan(xc::sky::half(sample+6)));
        assert(xc::sky::unpack(1,10)==0x1p-24f && xc::sky::unpack(15<<6,6)==1);
        xc::sky::Stats a;
        a.add(0,0,0,0);
        a.add(0,1,1,1);
        a.add(1,2,2,2);
        a.add(1,NAN,0,0);
        assert(a.mean(0)==0.5 && a.mean(1)==2 && a.white==2 && a.invalid==1 && a.peak==2);
    }
    {
        xc::sky::Probe probe;
        unsigned logs=0;
        auto report=[&](unsigned sec,bool cut,unsigned matches,unsigned count) {
            ++logs;
            assert(cut==(sec>=4 && sec<8));
            if(sec==12) assert(count==120 && matches==40);
        };
        probe.extract(100,report);
        assert(!logs && !probe.cut);
        xc::sky::request=500;
        for(unsigned t=0;t<=12000;t+=100) {
            probe.extract(500+t,report);
            assert(probe.cut==(t>=4000 && t<8000));
            if(probe.cut) probe.applied();
        }
        assert(!xc::sky::request && logs==13);
        xc::sky::request=15000;
        probe.extract(20000,report);
        assert(probe.cut);
        probe.extract(97000,[](auto...){});
        assert(!xc::sky::request && !probe.cut);
    }
    ps5::CueSync cue;
    for (unsigned flags=0; flags<512; ++flags) {
        cue.begin(true);
        cue.play(0);
        assert(cue.ready(flags,0)==((flags&0x185)==0x85));
        assert(!cue.ready(flags,0));
    }
    cue.begin(false); cue.play(1); assert(!cue.ready(0x85,0));
    cue.begin(true); cue.play(UINT64_MAX); assert(!cue.ready(0x85,0));
    cue.begin(true); cue.play(1); assert(!cue.ready(0x85,0x3f800000));
    cue.begin(true); cue.play(1); assert(cue.ready(0x85,0x80000000));
    cue.note_post(); cue.submit(); assert(!cue.finish());
    cue.submit(); cue.note_post(); assert(cue.finish()); assert(!cue.finish());
    constexpr float tick60=1.f/60;
    assert(ps5::pace_scene(false,true,false,false,false));
    assert(ps5::pace_scene(true,false,false,false,false));
    assert(!ps5::pace_scene(false,false,false,false,false));
    assert(!ps5::pace_scene(false,true,true,false,false));
    assert(!ps5::pace_scene(false,true,false,true,false));
    assert(!ps5::pace_scene(false,true,false,false,true));
    // 模拟提前提交时送显通知隔帧合并。每个边界记时一次，不能将没收到的新图当作新帧。
    for (bool event:{false,true}) {
        unsigned samples=0;
        for (unsigned frame=0;frame<600;++frame) {
            ps5::Boundary b;
            b.continuous=b.fifo=ps5::pace_scene(false,event,false,false,false);
            b.paced=(frame%2)==0 || b.fill_gap(true,false);
            samples+=b.paced;
            b.finish(b.paced && b.fifo,1200);
            assert(b.release==event);
            assert(ps5::render_period(tick60,false,.001f,b.release)==tick60);
        }
        assert(samples==(event?600u:300u));
    }
    assert(ps5::fifo_output(59.94,true,true));
    assert(!ps5::fifo_output(60,false,true) && !ps5::fifo_output(60,true,false));
    assert(!ps5::fifo_output(119.88,true,true) && !ps5::fifo_output(50,true,true));
    assert(!ps5::fresh_present(1,0) && !ps5::fresh_present(1,2));
    assert(ps5::fresh_present(50000000,1) && !ps5::fresh_present(50000001,1));
    ps5::Boundary gate;
    gate.finish(true,1200);
    assert(!gate.release);
    gate.paced=true;
    gate.finish(true,1200);
    assert(gate.release && ps5::render_period(tick60,true,.001f,true)==0);
    assert(ps5::render_period(tick60,false,.001f,true)==tick60);
    assert(ps5::render_period(tick60*2,true,.001f,true)==tick60*2);
    gate.finish(true,0);
    assert(!gate.release);
    gate.finish(false,1200);
    assert(!gate.release);
    gate.begin();
    assert(!gate.paced && !gate.release);
#ifdef XC_DEVTOOLS
    gate.sample(tick60);
    gate.sample(tick60);
    assert(gate.steps==1 && gate.seconds==tick60);
    gate.begin();
    gate.sample(tick60);
    assert(gate.steps==2);
#endif
    gate.finish(true,1200);
    assert(!gate.release);
    assert(!gate.fill_gap(true,false));
    gate.continuous=true;
    assert(gate.fill_gap(true,false));
    assert(!gate.fill_gap(false,false) && !gate.fill_gap(true,true));
    gate.paced=true;
    assert(!gate.fill_gap(true,false));
    gate.begin();
    assert(!gate.continuous);
    // 余量只由场景、目标刷新率和用户预算决策，补帧延迟不改变下一次节拍。
    assert(ps5::margin_us(1200,59.94,true)==1200);
    assert(!ps5::margin_us(1200,60,false) && !ps5::margin_us(1200,30,true));
    assert(!ps5::margin_us(1200,0,true) && !ps5::margin_us(1200,120,true));
    assert(ps5::margin_us(9999,60,true)==1500 && !ps5::margin_us(-1,60,true));
    assert(ps5::render_period(tick60,true,0.001f)==tick60-0.001f);
    assert(ps5::render_period(tick60,false,0.001f)==tick60);
    assert(ps5::render_period(tick60*2,true,0.001f)==tick60*2);
    ps5::ToneCache tones;
    int probes=0;
    auto detect=[&] { ++probes; return ps5::ToneMatch{false,true}; };
    assert(tones.lookup(2,"first",0,detect).xc2);
    assert(!tones.lookup(2,"first",0,detect).generic && probes==1);
    assert(tones.lookup(1026,"other",0,detect).xc2 && probes==2);
    assert(tones.lookup(2,"first",0,detect).xc2 && probes==3);
    assert(tones.lookup(2,"first",1,detect).xc2 && probes==4);
    assert(tones.lookup(2,"",0,detect).xc2 && tones.lookup(2,"",0,detect).xc2 && probes==6);
    ps5::Camera camera;
    float vp[16]{};
    assert(!camera.jump(nullptr) && !camera.seen_view);
    assert(!camera.jump(vp) && !camera.seen_view);
    vp[11]=1;
    assert(!camera.jump(vp) && camera.seen_view);
    vp[3]=0.1f; vp[11]=0.995f;
    assert(!camera.jump(vp));
    vp[3]=1; vp[11]=0;
    assert(camera.jump(vp) && !camera.jump(vp));
    assert(!camera.jump(nullptr) && !camera.valid && camera.seen_view);
    vp[3]=-1;
    assert(!camera.jump(vp));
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
    assert(!ps5::separate_hud(true,false,ps5::in_event));
    assert(!ps5::separate_hud(true,true,false));
    assert(!ps5::separate_hud(false,false,false));
    assert(ps5::separate_hud(true,false,false));
    assert(history.update(true,2160,1152) && !history.update(true,2160,1152));
    assert(ps5::temporal_cut.exchange(false));
    ps5::note_scene(false,true);
    assert(!ps5::temporal_cut && !history.update(true,2160,1152));
    ps5::note_scene(false,false);
    assert(ps5::temporal_cut.exchange(false));
    assert(history.update(true,2160,1152) && history.update(true,1440,1152));
    ps5::note_scene(true,false);
    ps5::note_scene(false,false);
    assert(ps5::temporal_cut.exchange(false) && !ps5::temporal_cut.exchange(false));
    assert(history.update(true,1440,1152) && !history.update(true,1440,1152));
    Settings s{Method::mihawk, Mode::adaptive, full};
    assert(fg_output_period(119.88) == fg_output_period(59.94));
    assert(fg_output_period(60) == 16666667);
    // 自适应补帧决策必须随原本的视图走，渲染队列的等待不能再拆下一张短步。
    for (auto method : {Method::mihawk,Method::lsfg}) {
        Pacer p;
        auto settings=s;
        settings.method=method;
        assert(p.configure(settings));
        Decision d{};
        uint64_t stamp=1;
        auto run=[&](uint64_t ns,unsigned span,bool pair,bool cut=false,unsigned queued=0) {
            stamp+=ns;
            assert(p.begin({stamp,full,queued,false,cut,false,span},d));
            assert(d.generate==pair);
            assert(p.finish(true,d.generate));
        };
        run(16683333,2,false);
        run(27200000,1,false);
        run(12000000,2,true);
        run(16683333,2,false,true);
        run(16683333,2,false,false,2);
        run(50000000,2,false);
        run(16683333,1,false);
        assert(p.stats().gen==1 && p.stats().deferred==1);
        run(16683333,2,false,false,2);
        run(16683333,1,false);
        run(16683333,1,false);
        run(16683333,2,false,false,2);
        run(16683333,1,false,false,2);
        run(16683333,1,false);
        // 甲板实测的 11 组长步和短步提交间隔（微秒）。模拟有计划但取图失败。
        constexpr unsigned late[][2]={{21266,21140},{21021,20983},{21327,20213},{21054,22143},
            {21721,20661},{21114,20939},{21348,20544},{21237,20759},{20764,21112},
            {21600,20466},{21556,20592}};
        for (auto& sample:late) {
            run(16683333,1,false);
            stamp+=sample[0]*1000;
            assert(p.begin({stamp,full,0,false,false,false,2},d) && d.generate);
            assert(p.finish(true,false));
            run(sample[1]*1000,1,false);
            run(16683333,2,true);
        }
        // 退出联动后，第一张没有周期数的视图也不能补上一张的缺口。
        run(24000000,2,false,false,2);
        run(25000000,0,false);
        run(28000000,0,true);
        run(16683333,1,false);
        settings.mode=Mode::double_rate;
        assert(p.configure(settings));
        run(33333333,1,false);
        run(33333333,1,true);
    }
    // 每五张真实帧恰好跨六个周期。较长的第一张应分摊两次刷新，此后不追补短帧。
    for (auto method : {Method::mihawk,Method::lsfg}) {
        Pacer cadence;
        auto cfg=s;
        cfg.method=method;
        assert(cadence.configure(cfg));
        uint64_t stamp=1;
        Decision choice{};
        assert(cadence.begin({stamp,full},choice) && cadence.finish(true,false));
        for (int n=0;n<600;++n) {
            for (int j=0;j<5;++j) {
                stamp+=j==0 ? 24000000 : 19000000;
                assert(cadence.begin({stamp,full},choice));
                assert(choice.generate==(j==0));
                assert(cadence.finish(true,choice.generate));
            }
        }
        assert(cadence.stats().gen==600 && cadence.stats().out()==3601);
    }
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

    for (auto method : {Method::mihawk,Method::lsfg}) {
        Pacer delayed;
        Settings cfg{method,Mode::adaptive,full,59.94,true};
        assert(delayed.configure(cfg));
        uint64_t stamp=1000000000;
        auto feed=[&](uint64_t gap, unsigned span,bool cut=false) {
            Decision decision{};
            stamp+=gap;
            assert(delayed.begin({stamp,full,0,false,cut,false,span,true},decision));
            assert(delayed.finish(true,decision.generate));
            return decision;
        };
        assert(feed(16683350,1).reset);
        assert(feed(56000000,2).generate);
        assert(!feed(56000000,1).generate);
        assert(!feed(56000000,0).generate);
        assert(!feed(56000000,2,true).generate);
        assert(!feed(70000000,2).generate);
        assert(!feed(0,2).generate);
        assert(feed(16683350,2).generate);
    }
    // 连续约五小时的时间戳，混合掉帧、队列拥堵、接收失败、重复帧和切场。
    Pacer long_run;
    s.mode=Mode::adaptive;
    s.low_latency=true;
    assert(long_run.configure(s));
    uint64_t real=0,gen=0,rep=0;
    for (unsigned i=1;i<=1000000;++i) {
        now+=16666667+i%9*700000;
        bool repeat=i%113==0,cut=i%301==0;
        bool accepted=i%401!=0;
        assert(long_run.begin({now,(i/400)%2?small:full,i%11==0?2u:0u,false,cut,repeat},d));
        if (d.reset || cut || repeat || i%11==0) assert(!d.generate);
        bool shown=d.generate && accepted && i%5!=0;
        assert(long_run.finish(accepted,shown,shown?3000000:0));
        if (accepted) ++(repeat?rep:real);
        gen+=shown;
    }
    auto totals=long_run.stats();
    assert(gen && gen<real && totals.real==real && totals.gen==gen && totals.rep==rep);
    assert(totals.out()==real+gen+rep);
    printf("million real=%llu gen=%llu rep=%llu\n",(unsigned long long)real,
           (unsigned long long)gen,(unsigned long long)rep);
}
