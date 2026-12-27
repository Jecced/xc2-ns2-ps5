// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "index_art.hpp"
#include "initial_setup.hpp"
#include "flight.hpp"
#include "pipeline_boot.hpp"
#include "full_prepare.hpp"
#include <functional>
#include "nxrt/diag.h"
#include "nxrt/config.h"
extern "C" const char* xc3n2_ps5_writable_root();
#include "nxrt/gfx.h"
#include "nxrt/log.h"
#include "nxrt/overlay.h"
#include "nxrt/platform.h"
#include "nxrt/play.h"
#include <chrono>
#include <thread>

namespace xc::loading {
inline bool prepare(nxrt::gfx::Renderer& renderer,bool audio_missing,bool optional=true,
                    const std::function<bool()>& start_backend={}) {
    using namespace std::chrono;
    std::string cache;
    if(!boot::local_session) {
        // 静态版仍可自备外部着色器。独立版只用本次原包验证过的产物。
        const auto dir=std::string(xc3n2_ps5_writable_root())+"/shader_cache";
        const auto configured=nxrt::config_get_str("nvn","shader_cache","");
        if(configured.empty() ? !shaders::existing_programs("/app0/shader_cache/programs.bin") :
           (configured==dir+"/spirv" || configured==dir+"/spirv/")) cache=dir;
    }
    std::vector<uint8_t> cover;
    const auto plan_begin=steady_clock::now();
    Setup setup(audio_missing,cache,nullptr,nullptr,optional,&cover);
    const auto plan_time=duration_cast<microseconds>(steady_clock::now()-plan_begin).count();
    auto& plan=setup.index;
    NXLOG_I("package","index plan pending=%zu reused=%u bytes=%llu",
            plan.jobs.size(),plan.reused,(unsigned long long)plan.total);
    auto publish=[&] {
        if(!art::register_title || setup.art_dir.empty()) return;
        try {
            auto result=art::install("/data/homebrew/PPSA89202/sce_sys",setup.art_dir,
                                     pack::catalog().archive_id,art::register_title);
            if(result==art::Result::registered) NXLOG_I("package","home registration accepted, shell unverified");
            else if(result==art::Result::declined)
                NXLOG_W("package","home art ready, registration unavailable. Refresh PPSA89202 with the application manager");
            else if(result!=art::Result::unmanaged)
                NXLOG_W("package","home registration pending status=%d",int(result));
        } catch (...) { NXLOG_W("package","home registration failed"); }
    };
    if (!setup.count) { publish(); return !start_backend || start_backend(); }
    const bool zh=use_chinese();
    const unsigned stages=setup.count+unsigned(bool(start_backend));
    NXLOG_I("package","setup begin steps=%u locale=%s",stages,zh?"zh":"en");
    auto start=steady_clock::now();
    unsigned frames=0,painted=0;
    View v{};
    std::thread worker;
    try {
        worker=std::thread([&]{setup.run();});
    } catch (...) {
        NXLOG_W("package","setup worker unavailable, using normal reader");
        return !setup.session;
    }
    struct Finish {
        pack::IndexPlan& plan;
        std::thread& worker;
        ~Finish() {
            if (worker.joinable()) { plan.stop=1; worker.join(); }
            nxrt::play::set_hud_callback({});
            pack::preparing=false;
        }
    } finish{plan,worker};
    pack::preparing=true;
    auto upload=[&] {
        const auto upload_begin=steady_clock::now();
        uint64_t image=0;
        if(cover.size()==art::dds_size) {
            try {
                image=nxrt::play::create_hud_texture_bc7(art::width,art::height,
                    cover.data()+art::dds_header_size,cover.size()-art::dds_header_size);
            } catch(...) { NXLOG_W("package","cover upload unavailable"); }
        }
        art::loading_texture.store(image);
        const auto bytes=cover.size();
        std::vector<uint8_t>().swap(cover);
        NXLOG_I("package","loader cover bytes=%zu uploaded=%d plan_us=%lld upload_us=%lld",
                bytes,int(image!=0),(long long)plan_time,
                (long long)duration_cast<microseconds>(steady_clock::now()-upload_begin).count());
        return image!=0;
    };
    if(!cover.empty()) upload();
    nxrt::play::set_hud_callback([&](const nxrt::gfx::HudCanvas& c) {
        const auto image=art::loading_texture.load();
        if (c.draw_list && c.font) {
            draw(*static_cast<ImDrawList*>(c.draw_list),static_cast<ImFont*>(c.font),c.width,c.height,v,ImTextureID(image));
            ++painted;
        }
    });
    // 普通启动先用简洁加载页。只有缓存校验明确要求重建时才切到详细进度。
    bool compact=setup.count==2 && setup.paired_at(0);
    unsigned compact_frames=0,detail_frames=0;
    auto present=[&] {
        v.compact=compact;
        if(compact_load(v)) ++compact_frames;
        else ++detail_frames;
        nxrt::diag_progress();
        nxrt::gfx::FrameInfo frame{};
        if(!renderer.begin_frame(&frame)) return false;
        const auto before=painted;
        renderer.end_frame();
        ++frames;
        return painted>before;
    };
    unsigned last=setup.count,nextMark=10,nextGraphics=10;
    auto changed=start;
    steady_clock::time_point revealed{};
    for (;;) {
        auto now=steady_clock::now();
        nxrt::platform::pump_events();
        if (nxrt::platform::quit_requested()) { plan.stop=1; break; }
        const bool finished=setup.finished.load();
        const unsigned i=setup.current.load();
        if(setup.take_cover(cover) && upload()) {
            now=revealed=steady_clock::now();
            NXLOG_I("package","loader artwork ready elapsed_ms=%lld",
                (long long)duration_cast<milliseconds>(now-start).count());
        }
        if(compact && setup.session->rebuilding.load()) compact=false;
        const auto step=setup.steps[i];
        if (last!=i) {
            last=i;
            nextMark=10;
            changed=now;
            NXLOG_I("package","setup step=%u/%u kind=%u",i+1,stages,unsigned(step));
        }
        const bool indexing=step==Step::index;
        const auto done=setup.progress[i].load();
        // 首次编译可能持续数分钟。每十分之一记录一次，日志只含阶段和耗时。
        if ((step==Step::program || step==Step::graphics) && done>=nextMark && done<100) {
            NXLOG_I("package","setup kind=%u progress=%u elapsed_ms=%lld",unsigned(step),done,
                    (long long)duration_cast<milliseconds>(now-changed).count());
            nextMark=(done/10+1)*10;
            nxrt::log_flush();
        }
        const bool paired=setup.paired_at(i);
        const unsigned graphics=paired?setup.progress[i+1].load():0;
        if(paired && graphics>=nextGraphics && graphics<100) {
            NXLOG_I("package","setup kind=%u progress=%u elapsed_ms=%lld",unsigned(Step::graphics),graphics,
                    (long long)duration_cast<milliseconds>(now-changed).count());
            nextGraphics=(graphics/10+1)*10;
            nxrt::log_flush();
        }
        const bool percent=step==Step::shaders || step==Step::program || step==Step::graphics;
        const unsigned count=percent?100:step==Step::art?21:step==Step::buttons?buttons:step==Step::audio?pack::audio_count:pack::startup_count;
        const bool failed=finished && setup.failures.load()!=0;
        v={indexing?plan.jobs[plan.current.load()].label:"",i+1,stages,
            indexing?double(plan.scanned()):double(done),indexing?double(plan.total):double(count),
            duration<double>(now-start).count(),finished && !failed,failed,step,zh,done,count,
            duration<double>(now-changed).count(),setup.blocked(),paired,graphics};
        if(revealed!=steady_clock::time_point{})
            v.cover_alpha=fade_alpha(duration_cast<microseconds>(now-revealed).count());
        if(finished && !setup.blocked() && start_backend) {
            // CPU、着色器和资源任务都已交接，不让新后端读到半成品。
            worker.join();
            if(!start_backend()) return false;
            unsigned base=0;
            if(nxrt::config_get_bool("nvn","prewarm",true) &&
               nxrt::config_get_bool("nvn","prewarm_boot",true)) {
                const auto part_begin=steady_clock::now();
                ps5::full::Work work;
                if(boot::local_session) work.trim=boot::local_session->trimParts;
                auto next_report=part_begin+seconds(15);
                auto forecast_begin=steady_clock::time_point{};
                std::thread compile;
                struct Join {
                    ps5::full::Work& work;
                    std::thread& thread;
                    ~Join(){ work.cancel=true; if(thread.joinable()) thread.join(); }
                } join{work,compile};
                try {
                    compile=std::thread([&]{
                        try {
                            nxrt::nvn::be::gpu::xc_prepare_all(work);
                            nxrt::nvn::be::gpu::xc_prepare_predictions(work);
                        }
                        catch(...) { NXLOG_W("package","shader parts unavailable, continue on demand"); }
                        work.finished=true;
                    });
                } catch(...) {
                    NXLOG_W("package","shader parts worker unavailable");
                    work.finished=true;
                }
                while(!work.finished.load()) {
                    const auto tick=steady_clock::now();
                    nxrt::platform::pump_events();
                    if(nxrt::platform::quit_requested()) return false;
                    const bool predicting=work.predicting.load();
                    if(predicting && forecast_begin==steady_clock::time_point{}) forecast_begin=tick;
                    const auto done=predicting?work.pred_done.load():work.done.load();
                    const auto total=predicting?work.pred_total.load():ps5::full::jobs;
                    const auto phase=predicting?forecast_begin:part_begin;
                    const double time=duration<double>(tick-phase).count();
                    if(tick>=next_report) {
                        next_report=tick+seconds(15);
                        NXLOG_I("package","prepare phase=%s done=%u/%u elapsed_ms=%lld",predicting?"variants":"parts",done,total,
                                (long long)duration_cast<milliseconds>(tick-phase).count());
                        nxrt::log_flush();
                    }
                    if(work.compiling.load() || predicting) compact=false;
                    const double local=predicting?double(done)/std::max(1u,total):ps5::full::fraction(done,work.supplement.load());
                    const double first=predicting?0:ps5::full::fraction(work.resumed.load(),work.supplement.load());
                    const double offset=work.compiling.load()?.5:0.;
                    v={"",stages,stages,predicting?offset+(.9-offset)*local:.5*local,1.,duration<double>(tick-start).count(),
                       false,false,predicting?Step::forecast:Step::parts,zh,done,total,time};
                    v.eta=remaining(time,first,local);
                    present();
                    std::this_thread::sleep_until(tick+milliseconds(33));
                }
                if(work.done.load() || work.pred_total.load()) { base=9; compact=false; }
            }
            const auto begin=steady_clock::now();
            if(ps5::prime::begin()) {
                compact=false;
                ps5::prime::Budget budget;
                for(;;) {
                    const auto tick=steady_clock::now();
                    nxrt::platform::pump_events();
                    if(nxrt::platform::quit_requested()) return false;
                    const auto p=ps5::prime::progress();
                    const auto elapsed=duration_cast<milliseconds>(tick-begin).count();
                    if(!budget.wait(p,elapsed)) {
                        if(p.complete() && p.built) ps5::prime::persist();
                        NXLOG_I("package","pipeline boot built=%u failed=%u jobs=%u background=%d elapsed_ms=%lld",
                            p.built,p.failed,p.total,int(!p.complete()),(long long)elapsed);
                        break;
                    }
                    v={"",stages,stages,double(base)*p.total+p.done(),double(base+1)*p.total,duration<double>(tick-start).count(),
                       false,false,Step::pipelines,zh,p.done(),p.total,duration<double>(tick-begin).count()};
                    v.eta=remaining(v.stage_seconds,0,double(p.done())/std::max(1u,p.total));
                    present();
                    std::this_thread::sleep_until(tick+milliseconds(33));
                }
            }
            v={"",stages,stages,1.,1.,duration<double>(steady_clock::now()-start).count(),
               !failed,failed,Step::pipelines,zh};
        }
        present();
        if (finished) {
            if(!painted) break;
            if(v.blocked) {
                std::this_thread::sleep_for(milliseconds(1100));
                break;
            }
            // 非致命提示也要留出阅读时间。设备暂停时只短暂重试，不能卡住主线程。
            if(failed) std::this_thread::sleep_for(milliseconds(1100-fade_ms));
            const auto begin=steady_clock::now(),end=begin+milliseconds(fade_ms);
            bool black=false;
            const auto before=painted;
            for(;;) {
                const auto tick=steady_clock::now();
                nxrt::platform::pump_events();
                if(nxrt::platform::quit_requested()) { plan.stop=1; break; }
                v.seconds=duration<double>(tick-start).count();
                v.blackout=fade_alpha(duration_cast<microseconds>(tick-begin).count());
                black=present() && v.blackout==255;
                if(black || tick>=end+milliseconds(100)) break;
                const auto next=tick+microseconds(16667);
                std::this_thread::sleep_until(tick<end?std::min(next,end):next);
            }
            NXLOG_I("package","handoff fade frames=%u black=%d elapsed_us=%lld",painted-before,int(black),
                    (long long)duration_cast<microseconds>(steady_clock::now()-begin).count());
            break;
        }
        std::this_thread::sleep_until(now+milliseconds(33));
    }
    const bool cancelled=plan.stop.load()!=0;
    plan.stop=1;
    if(worker.joinable()) worker.join();
    if(!cancelled && !setup.blocked()) {
        if(frames) ps5::flight.last_setup_frame=ps5::flight.frame.load();
        publish();
    }
    NXLOG_I("package","loading screen compact=%u detailed=%u",compact_frames,detail_frames);
    if(setup.stats.records) NXLOG_I("package","shader sources records=%u distinct=%u embedded=%u",
        setup.stats.records,setup.stats.distinct,setup.stats.embedded);
    NXLOG_I("package","setup finish failures=%u cancelled=%d bytes=%llu presented=%u painted=%u elapsed_ms=%lld",
            setup.failures.load(),int(cancelled),(unsigned long long)plan.scanned(),frames,painted,
            (long long)duration_cast<milliseconds>(steady_clock::now()-start).count());
    return !cancelled && !setup.blocked();
}
}
