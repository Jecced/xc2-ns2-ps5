// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "index_art.hpp"
#include "initial_setup.hpp"
#include "nxrt/diag.h"
#include "nxrt/gfx.h"
#include "nxrt/log.h"
#include "nxrt/overlay.h"
#include "nxrt/platform.h"
#include "nxrt/play.h"
#include <chrono>
#include <thread>

namespace xc::loading {
inline void prepare(nxrt::gfx::Renderer& renderer,bool audio_missing) {
    using namespace std::chrono;
    Setup setup(audio_missing);
    auto& plan=setup.index;
    NXLOG_I("package","index plan pending=%zu reused=%u bytes=%llu",
            plan.jobs.size(),plan.reused,(unsigned long long)plan.total);
    if (!setup.count) return;
    const bool zh=use_chinese();
    NXLOG_I("package","setup begin steps=%u locale=%s",setup.count,zh?"zh":"en");
    auto start=steady_clock::now();
    unsigned frames=0,painted=0;
    View v{};
    std::thread worker;
    try {
        worker=std::thread([&]{setup.run();});
    } catch (...) {
        NXLOG_W("package","setup worker unavailable, using normal reader");
        return;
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
    nxrt::play::set_hud_callback([&](const nxrt::gfx::HudCanvas& c) {
        if (c.draw_list && c.font) {
            draw(*static_cast<ImDrawList*>(c.draw_list),static_cast<ImFont*>(c.font),c.width,c.height,v);
            ++painted;
        }
    });
    unsigned last=setup.count;
    auto changed=start;
    for (;;) {
        auto now=steady_clock::now();
        nxrt::platform::pump_events();
        if (nxrt::platform::quit_requested()) { plan.stop=1; break; }
        const bool finished=setup.finished.load();
        const unsigned i=setup.current.load();
        const auto step=setup.steps[i];
        if (last!=i) {
            last=i;
            changed=now;
            NXLOG_I("package","setup step=%u/%u kind=%u",i+1,setup.count,unsigned(step));
        }
        const bool indexing=step==Step::index;
        const auto done=setup.progress[i].load();
        const unsigned count=step==Step::art?21:step==Step::buttons?buttons:step==Step::audio?pack::audio_count:pack::startup_count;
        const bool failed=finished && setup.failures.load()!=0;
        v={indexing?plan.jobs[plan.current.load()].label:"",i+1,setup.count,
            indexing?double(plan.scanned()):double(done),indexing?double(plan.total):double(count),
            duration<double>(now-start).count(),finished && !failed,failed,step,zh,done,count,
            duration<double>(now-changed).count()};
        nxrt::diag_progress();
        nxrt::gfx::FrameInfo frame{};
        if (renderer.begin_frame(&frame)) {
            renderer.end_frame();
            ++frames;
        }
        if (finished) {
            if (painted) std::this_thread::sleep_for(milliseconds(failed?1100:320));
            break;
        }
        std::this_thread::sleep_until(now+milliseconds(33));
    }
    const bool cancelled=plan.stop.load()!=0;
    plan.stop=1;
    worker.join();
    NXLOG_I("package","setup finish failures=%u cancelled=%d bytes=%llu presented=%u painted=%u elapsed_ms=%lld",
            setup.failures.load(),int(cancelled),(unsigned long long)plan.scanned(),frames,painted,
            (long long)duration_cast<milliseconds>(steady_clock::now()-start).count());
}
}
