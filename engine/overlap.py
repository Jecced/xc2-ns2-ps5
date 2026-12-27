# SPDX-License-Identifier: GPL-3.0-or-later
"""只改固定版本的 NVN 适配层，生成时检查每个锚点。"""


def apply(name,s,once):
    if name not in ("nvn_gpu.cpp","nvn_replay.cpp","api_device.cpp"):
        return s
    s='#include "overlap.hpp"\n#include "detail_log.hpp"\n'+s
    if name=="api_device.cpp":
        key="    if (slot_serial && wait_on) be::gpu::wait_serial(slot_serial, UINT64_MAX);"
        return once(s,key,key+"""
    xc::flow::wait_us.store(uint32_t(std::chrono::duration_cast<std::chrono::microseconds>(
        GuestNvnProf::clk::now()-t0).count()),std::memory_order_relaxed);""")
    if name=="nvn_replay.cpp":
        return once(s,"    ++g_split_since;", """    if (xc::flow::current) ++xc::flow::current->draws;
    ++g_split_since;""")
    s='#include "metrics.hpp"\n'+s
    s=once(s,"    bool timed = false;", """    xc::flow::Sample xc_frame;
    bool timed = false;""")
    s=once(s,"    bool aborted = false;", """    s.xc_frame={serial,xc::flow::now(),xc::ps5::render_extent.load(std::memory_order_relaxed)};
    xc::flow::current=&s.xc_frame;
    const auto xc_end=on_exit([] { xc::flow::current=nullptr; });
    bool aborted = false;""")
    s=once(s,"    if (g->gpool && !aborted)", """    s.xc_frame.replay=uint32_t(xc::flow::now()-s.xc_frame.begin);
    s.xc_frame.extent=xc::ps5::render_extent.load(std::memory_order_relaxed);
    if (g->gpool && !aborted)""")
    key="            g->ctr.gpu_busy_ns.fetch_add(static_cast<uint64_t>(ns), std::memory_order_relaxed);"
    return once(s,key,key+"""
            if (xc::flow::collect(s.xc_frame,uint64_t(ns/1000.))) {
                const auto& w=xc::flow::latest;
                XC_DETAIL_I("xc2.flow","serial=%llu..%llu height=%u replay_us=%u gpu_us=%u draws=%u cuts=%u early=%u saved=%u barriers=%u",
                    (unsigned long long)w.first,(unsigned long long)w.last,unsigned(w.extent),
                    unsigned(w.replay/w.n),unsigned(w.gpu/w.n),unsigned(w.draws/w.n),w.cuts,w.early,w.saved,w.barriers);
            }""")
