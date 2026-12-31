// SPDX-License-Identifier: GPL-3.0-or-later
#include "../engine/reporter.hpp"
#include "../engine/upscale_recovery.hpp"
#include "../engine/dynamic_resolution.hpp"
#include "../engine/resize_targets.hpp"
#include <cassert>
#include <filesystem>
#include <fstream>
#include <unistd.h>
int main() {
    {
        xc::ps5::FrameGpu timer;
        const auto first=timer.start();
        assert(first && !timer.start() && timer.close(true)==first);
        timer.stamp(first,true,12,32,1000.);
        timer.stamp(first,false,0xfffffff8u,32,1000.);
        timer.stamp(first,false,1,32,1000.);
        const auto a=timer.take();
        assert(a.samples==1 && a.mean()>0.01999 && a.mean()<0.02001);
        const auto next=timer.start();
        timer.stamp(next,false,1,64,1.);
        timer.reset();
        timer.stamp(next,true,100,64,1.);
        assert(!timer.close(true) && timer.take().mean()==-1.);
        const auto abandoned=timer.start();
        assert(!timer.close(false));
        for(unsigned i=0;i<64;i++) { timer.start(); timer.close(false); }
        timer.stamp(abandoned,false,1,64,1.);
        timer.stamp(abandoned,true,101,64,1.);
        assert(!timer.take().samples);
        const auto ok=timer.start();
        timer.stamp(ok,false,1,64,1.);
        timer.stamp(timer.close(true),true,20000001,64,1.);
        assert(timer.take().mean()==20.);
    }
    {
        using namespace xc::ps5;
        static_assert(scene_target(2560,1440,false) && scene_target(2560,720,false));
        static_assert(scene_target(1920,1080,true) && scene_target(1536,864,true));
        static_assert(!scene_target(3840,2160,false) && !scene_target(1280,720,true));
        static_assert(!scene_target(2048,2048,false) && !scene_target(2048,2048,true));
        static_assert(step_targets(2176,1224)==step_bit(1224));
        static_assert(step_targets(1088,616)==step_bit(1224));
        static_assert(step_targets(1088,612)==step_bit(1224));
        static_assert(step_targets(1280,720)==(step_bit(720)|step_bit(1440)|auto_level));
        static_assert(step_targets(1216,684)==auto_level && step_targets(608,344)==auto_level);
        static_assert(step_targets(1120,632)==auto_level && !step_targets(1120,630));
        static_assert(step_targets(1024,576)&auto_level);
        static_assert(step_targets(960,540)==(step_bit(1080)|auto_level));
        static_assert(!step_targets(1088,618) && !step_targets(3840,2160));
        static_assert(dedicated_target(3840,2160) && dedicated_target(3840,1080));
        static_assert(dedicated_target(2560,1440) && dedicated_target(1472,828));
        static_assert(!dedicated_target(1280,720) && !dedicated_target(2560,720));
        static_assert(!dedicated_target(2048,2048));
        ResizeHistory history;
        auto view=[&](uint64_t w,uint32_t h,bool automatic=false) {
            history.observe((w<<32)|h,automatic);
        };
        view(2560,1440);
        for(unsigned i=0;i<7;++i)view(2176,1224);
        assert(!history.take());
        // 快速切回同一档时取消回收。自动档仍在旧尺寸时不推进计数。
        view(2560,1440);
        for(unsigned i=0;i<10;++i)view(2560,1440,true);
        assert(!history.take());
        for(unsigned i=0;i<7;++i)view(2560,1440);
        assert(history.take()==step_bit(1224) && !history.take());
        for(unsigned i=0;i<8;++i)view(1280,720,true);
        assert(history.take()==step_bit(1440));
        for(unsigned i=0;i<10;++i) {
            view(1216,684,true);
            view(1120,632,true);
            view(1280,720,true);
        }
        assert(!history.take());
        for(unsigned i=0;i<8;++i)view(1280,720);
        assert(history.take()==auto_level && !history.take());
        constexpr int64_t mib=1ll<<20;
        // 两块可用区各自小于准入值，合计足够。小洞、重叠回报和越界不能重复计数。
        auto read=[](auto query) {return ResizeRoom::read(1536*mib,768*mib,query);};
        auto split=read([](int64_t lo,int64_t hi,int64_t& pos,size_t& n) {
            if (!lo && hi==1536*mib) {pos=512*mib;n=448*mib;}
            else if (!lo) {pos=0;n=352*mib;}
            else {pos=lo;n=16*mib;}
            return true;
        });
        assert(split.largest==448*mib && split.usable==800*mib);
        auto repeat=read([](int64_t,int64_t,int64_t& pos,size_t& n) {
            pos=256*mib;n=480*mib;return true;
        });
        assert(repeat.usable==480*mib);
        auto small=read([](int64_t lo,int64_t,int64_t& pos,size_t& n){
            pos=lo;n=64*mib;return true;
        });
        assert(small.largest==64*mib && !small.usable);
        auto pooled=read([](int64_t lo,int64_t,int64_t& pos,size_t& n){
            pos=lo;n=lo?ResizeRoom::block:384*mib;return true;
        });
        assert(pooled.largest==384*mib && pooled.usable>=768*mib);
        assert(!read([](int64_t,int64_t hi,int64_t& pos,size_t& n){
            pos=hi-1;n=SIZE_MAX;return true;
        }).usable);
        assert(!read([](auto...){return false;}).usable);
        unsigned calls=0;
        auto bounded=ResizeRoom::read(1ll<<40,1ull<<39,[&](int64_t lo,int64_t,int64_t& pos,size_t& n){
            ++calls;pos=lo+128*mib;n=128*mib;return true;
        });
        assert(calls==32 && bounded.usable==32*128*mib);
    }
    {
        using namespace xc::ps5;
        DynamicResolution d;
        int drains=0,writes=0,restored=-1;
        uint64_t room=DynamicResolution::required_4k(true)-1;
        bool writable=true;
        auto finish=[&](bool ready) {
            d.after_present=ready;
            d.finish_menu(true,[&]{++drains;return room;},
                [&](int i){++writes;restored=i;return writable;});
        };
        d.pending=dynamic_60;finish(true);
        assert(!drains && d.request==1440 && d.current==dynamic_60);
        d.pending=native_4k;finish(false);
        assert(!drains && d.pending==native_4k);
        finish(true);
        assert(drains==1 && writes==1 && restored==dynamic_60 && d.reverted==dynamic_60);
        assert(d.current==dynamic_60 && d.request==1440 && d.target==1440 && d.pending==-1);
        d.allocation_failed();finish(true);
        assert(drains==1 && writes==1);
        ++room;d.pending=native_4k;finish(true);
        assert(drains==2 && d.current==native_4k && d.target==2160 && !d.request);
        for(int i=0;i<20000;++i) d.allocation_failed();
        finish(false);
        assert(drains==3 && writes==2 && restored==0 && !d.restore_failed);
        assert(d.current==0 && d.target==1440 && !d.request && !d.failed_4k);
        finish(true);assert(drains==3 && writes==2);
        d.pending=native_4k;finish(true);
        d.pending=automatic;finish(true);
        assert(d.current==automatic && d.target==0 && drains==5 && writes==2);
        room=0;writable=false;d.pending=native_4k;finish(true);
        assert(d.restore_failed && d.current==automatic && d.reverted==automatic && d.target==0);
    }
    {
        xc::ps5::DynamicResolution d;
        uint64_t now=0;
        auto run=[&](unsigned n,unsigned fps,bool ready=true,int actual=0) {
            for (unsigned i=0;i<n;++i) {
                int h=actual?actual:d.request.load();
                now+=1000000000/fps;
                d.frame(now,ready,(uint64_t(d.width(h))<<32)|unsigned(h));
            }
        };
        run(80,34);
        assert(!d.request);
        d.request=1440;
        run(60,30,false);
        assert(d.request==1440);
        run(18,34);
        assert(d.request==1080);
        run(60,34,true,1440);
        assert(d.request==1080);
        run(150,45);
        assert(d.request==720);
        run(180,60);
        assert(d.request==720);
        run(115,60);
        assert(d.request==828);
        run(61,52);
        assert(d.request==720);
        run(600,60);
        assert(d.request==720);
        run(3200,60);
        assert(d.request==1440);
        now+=300000000;
        run(100,59);
        assert(d.request==1440);
        run(144,34);
        assert(d.request==720);
        // 关闭自动降档必须主动要求 1440p，覆盖还没取走的 720p 请求。
        d.pending=0;
        assert(!d.apply_menu(false) && d.request==720);
        assert(d.apply_menu(true) && d.request==0 && d.target.exchange(-1)==1440);
        run(150,34,true,1440);
        assert(!d.request && d.target==-1);
        d.pending=xc::ps5::dynamic_60;
        assert(d.apply_menu(true) && d.request==1440 && !d.last && !d.backoff && !d.settle);
        run(80,34,true,720);
        assert(d.request==1440);
        run(18,34);
        assert(d.request==1080);
        d.at60=false;
        d.pending=xc::ps5::dynamic_60;
        assert(d.apply_menu(true) && !d.request && d.target==1440);
        d.supported=false;
        d.pending=2;
        assert(!d.apply_menu(true) && d.target==1440);
    }
    namespace fs=std::filesystem;
    using namespace xc::ps5;
    {
        // 真机自动档连续变化的四种输入共享同一分配，切回 1440p 后不再用 720p 上限。
        for (auto h:{576u,632u,684u,720u}) assert(auto_inputs(h*16/9,h,1920,1080));
        assert(!auto_inputs(1920,1080,1920,1080) && !auto_inputs(1280,720,2560,1440));
        static_assert(dynamic_inputs(1280,720,2560,1440,false));
        static_assert(dynamic_inputs(2560,1440,2560,1440,true));
        static_assert(!dynamic_inputs(2560,1440,2560,1440,false));
        static_assert(!dynamic_inputs(3840,2160,2560,1440,true));
        static_assert(!dynamic_inputs(1280,720,1920,1080,true));
        static_assert(!dynamic_inputs(0,0,2560,1440,true));
        UpscaleRecovery recovery;
        recovery.sdk_blocked=true;
        for (unsigned gap:{6u,12u,24u,48u,96u,96u}) {
            recovery.failed();
            for(unsigned i=0;i<gap;++i) assert(recovery.wait());
            assert(!recovery.wait());
        }
        recovery.recovered();
        assert(recovery.sdk_blocked && !recovery.delay);
        recovery.failed();
        recovery.reset();
        assert(!recovery.wait() && !recovery.sdk_blocked);
    }
    Monitor repeated;
    for (unsigned i=0;i<=120;++i)
        repeated.sample(i*1000000000ull/60+1,true,false,i%2,false);
    assert(!repeated.summarized && repeated.pairs.plain==0 && repeated.pairs.split==0);
    auto timing=repeated.timing();
    assert(repeated.summarized && repeated.timing().p99_us==timing.p99_us);
    // 异步日志使用拷贝；显示窗口内连续绘制不能每帧重新排序。
    Monitor hud=repeated;
    assert(!hud.sample(2025000001ull,true,false,false,false));
    assert(hud.timing().samples==timing.samples);
    assert(hud.sample(3000000001ull,true,false,false,false));
    assert(!hud.summarized && hud.timing().samples>timing.samples);
    hud.clear_history();
    assert(!hud.summarized && !hud.timing().samples);

    assert(timing.samples==60 && timing.p99_us==33333 && repeated.real==30 && repeated.rep==30);
    repeated.gpu_sample(1,true,2000000);
    assert(repeated.fg_ms==2);
    repeated.gpu_sample(500000001,false,0);
    assert(!repeated.gpu_stamp && !repeated.fg_ms);
    uint64_t ns=2016666667ull;
    auto read=[&]{ return ns; };
    home.change(true,read);
    ns+=11814000000ull;
    assert(!repeated.sample(ns,true,false,false,false));
    home.change(false,read);
    for (unsigned i=0;i<=60;++i)
        assert(repeated.sample(ns+i*1000000000ull/60,true,false,false,false)==(i==60));
    assert(repeated.real==60 && repeated.rep==0 && repeated.times.summarize().p99_us==16666);
    assert(!repeated.primed);
    Monitor m;
    m.logging=true;
    Camera cam;
    float vp[16]{};
    {
        Monitor tilted{};
        assert(tilted.turning.tilt()==-1);
        Camera down{};
        vp[7]=-0.5f;
        vp[11]=std::sqrt(0.75f);
        down.jump(vp);
        tilted.view(1,down,true);
        tilted.view(2,down,false);
        assert(tilted.turning.valid==1 && std::abs(tilted.turning.tilt()-30)<1e-5);
        vp[7]=0;
    }
    vp[11]=1;
    auto view=[&](uint64_t ms,float dir,bool usable=true) {
        vp[3]=dir;
        cam.jump(vp);
        m.view(ms*1000000,cam,usable);
    };
    view(10,0);
    view(30,0.01f);
    vp[12]=4;
    view(50,0.010001f);
    view(70,0.02f);
    view(90,0.02f);
    view(220,0.03f);
    view(240,0.03f,false);
    view(300,0.04f);
    vp[11]=-1;
    view(320,0);
    assert(!cam.turned && cam.cut);
    xc::builtin::session.protect=true;
    xc::builtin::session.protected_hits=5;
    xc::builtin::session.outside_hits=9;
    xc::builtin::session.unknown_hits=1;
    for (unsigned i=0;i<=50;++i)
        assert(m.sample(i*20000000ull+1,true,i%5==1,i%10==2,i==4)==(i==50));
    xc::builtin::session.protect=false;
    assert(m.real==45 && m.gen==10 && m.rep==5 && m.out==60 && m.deferred==1);
    assert(m.pairs.split==10 && m.pairs.plain==35 && !m.pairs.consecutive);
    assert(m.pairs.split_us==200000 && m.pairs.plain_us==800000);
    assert(!m.turning.valid && !m.last_turn);
    m.phases({100,12});
    m.phases({190,57,0,0,0,0,0,0,0,0,45,90,135,180,225,675,540});
    m.whole_gpu={2,37.,20.};
    assert(m.ms[0]==2 && m.ms[1]==1);
    auto t=m.timing();
    auto off=m;
    off.logging=false;
    assert(off.sample(2000000001ull,true,true,false,false));
    assert(!off.primed && !off.last_split && !off.pairs.split && !off.pairs.plain);
    off.logging=true;
    off.phases({280,102});
    assert(off.ms[0]==0 && off.ms[1]==0);
    assert(t.p95_us==40000 && t.low_fps==25 && t.over_budget==45);
    auto root=fs::temp_directory_path()/("xc-monitor-"+std::to_string(getpid()));
    assert(fs::create_directory(root));
    auto file=root/"perf.log";
    m.logging=false;
    assert(!m.report(file.c_str(),1,"hit") && !fs::exists(file));
    m.logging=true;
    note_render(1280,720);
    temporal_cut=false;
    reset_requested=false;
    note_render(2560,1440);
    assert(temporal_cut.exchange(false) && reset_requested.exchange(false));
    note_render(2560,1440);
    note_render(-1,0);
    assert(!temporal_cut && !reset_requested);
    m.width=3840; m.height=2160;
    for (int i=0;i<6;i++) assert(m.report(file.c_str(),1,"hit",256));
    assert(fs::exists(file.string()+".prev") && fs::file_size(file)<1024);
    std::ifstream in(file);
    std::string row;
    std::getline(in,row);
    assert(row.find("sleep_ms=1.000 wait_sync_ms=2.000 arbitrate_ms=3.000 process_key_ms=4.000 address_ms=5.000")!=std::string::npos);
    assert(row.find("guest_wait_ms=15.000 idle_ms=12.000 gpu_frame_ms=18.500 gpu_max_ms=20.000 gpu_n=2")!=std::string::npos);
    assert(row.find("cam_valid=8 cam_turn=4 cam_hold=1 cam_max_us=40000 cam_cut=1")!=std::string::npos);
    assert(row.find("guard=1 protected=5 outside=9 unknown=1")!=std::string::npos);
    assert(row.find(" cam_tilt_deg=0.0")!=std::string::npos);
    assert(row.find("render=2560x1440")!=std::string::npos && row.find("out=3840x2160")!=std::string::npos);
    in.close();
    Reporter writer;
    for (int i=0;i<2000;++i) writer.push(m,1,"async",file.c_str());
    static std::thread::id flush_thread;
    writer.push(m,2,"last",file.c_str(),[]{ flush_thread=std::this_thread::get_id(); });
    writer.close();
    assert(flush_thread!=std::thread::id{} && flush_thread!=std::this_thread::get_id());
    assert(!log_failed);
    std::ifstream saved(file);
    std::string last;
    while (std::getline(saved,row)) last=row;
    assert(last.find("cache=last")!=std::string::npos);
    fs::remove_all(root);
}
