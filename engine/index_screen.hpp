// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "index_art.hpp"
#include "package.hpp"
#include "nxrt/diag.h"
#include "nxrt/gfx.h"
#include "nxrt/log.h"
#include "nxrt/overlay.h"
#include "nxrt/platform.h"
#include "nxrt/play.h"
#include <chrono>
#include <thread>

namespace xc::loading {
inline void prepare(nxrt::gfx::Renderer& renderer) {
    using namespace std::chrono;
    pack::IndexPlan plan;
    NXLOG_I("package","index plan pending=%zu reused=%u bytes=%llu",
            plan.jobs.size(),plan.reused,(unsigned long long)plan.total);
    if (plan.jobs.empty()) return;
    auto start=steady_clock::now();
    unsigned frames=0,painted=0;
    View v{};
    std::thread worker;
    try {
        worker=std::thread([&]{plan.run();});
    } catch (...) {
        NXLOG_W("package","index worker unavailable, using normal reader");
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
    unsigned milestone=0;
    for (;;) {
        auto now=steady_clock::now();
        nxrt::platform::pump_events();
        if (nxrt::platform::quit_requested()) { plan.stop=1; break; }
        bool finished=plan.finished.load();
        unsigned i=plan.current.load();
        auto done=plan.scanned();
        v={plan.jobs[i].label,i+1,unsigned(plan.jobs.size()),double(done),double(plan.total),
            duration<double>(now-start).count(),finished && plan.ok,finished && !plan.ok};
        if (done*10>=milestone*plan.total || finished) {
            NXLOG_I("package","index progress bytes=%llu total=%llu item=%u/%u",
                (unsigned long long)done,(unsigned long long)plan.total,v.number,v.count);
            milestone=unsigned(done*10/plan.total)+1;
        }
        nxrt::diag_progress();
        nxrt::gfx::FrameInfo frame{};
        if (renderer.begin_frame(&frame)) {
            renderer.end_frame();
            ++frames;
        }
        if (finished) {
            if (painted) std::this_thread::sleep_for(milliseconds(plan.ok?320:1100));
            break;
        }
        std::this_thread::sleep_until(now+milliseconds(33));
    }
    plan.stop=1;
    worker.join();
    NXLOG_I("package","index finish ok=%d bytes=%llu presented=%u painted=%u elapsed_ms=%lld",
            int(plan.ok),(unsigned long long)plan.scanned(),frames,painted,
            (long long)duration_cast<milliseconds>(steady_clock::now()-start).count());
}
}
