# SPDX-License-Identifier: GPL-3.0-or-later
"""保持原有 GPU 资源生命周期。按提交携带采样，不跨帧猜测等待归属。"""


def sync(name, s, once):
    s = '#include "gpu_wait.hpp"\n' + s
    if name == "api_device.cpp":
        wait = "    if (slot_serial && wait_on) be::gpu::wait_serial(slot_serial, UINT64_MAX);"
        return once(s, wait, """    static const bool trace_slot=nxrt::config_get_bool("ps5","bench_enabled",false)
        && nxrt::config_get_bool("ps5","pace_trace",false);
    const auto wait_begin=trace_slot ? GuestNvnProf::clk::now() : t0;
""" + wait + """
    if (trace_slot) {
        const auto us=std::chrono::duration_cast<std::chrono::microseconds>(GuestNvnProf::clk::now()-wait_begin).count();
        xc::ps5::pending_slot={w,slot,slot_serial && wait_on ? uint64_t(us) : 0};
    }""")
    s = once(s, """    if (v > g->completed.load()) g->completed.store(v);
    return g->completed.load();""", "    return xc::ps5::publish_completed(g->completed,v);")
    # serial_done 返回 false 前已经请求刷新。保留等待后的异常计数器检查。
    s = once(s, """    if (timeout_ns == 0) return false;
    want_flush(serial);""", """    if (timeout_ns == 0) return false;
    if (g->completed.load() >= serial) return true;""")
    s = once(s, '    NXFT("present.call");', """    NXFT("present.call");
    const auto measured_slot=xc::ps5::consume_slot(window,index);""")
    s = once(s, "            present_on_render_thread(window, index);", """            xc::ps5::RenderSlotScope scope(measured_slot);
            present_on_render_thread(window, index);""")
    return once(s, """    Ref<Window> keep = Ref<Window>::share(window);
    {
        std::lock_guard<std::mutex> lk(g->qmu);
        g->queue.push_back([keep, index] {
            auto release = on_exit""", """    Ref<Window> keep = Ref<Window>::share(window);
    {
        std::lock_guard<std::mutex> lk(g->qmu);
        g->queue.push_back([keep, index, measured_slot] {
            xc::ps5::RenderSlotScope scope(measured_slot);
            auto release = on_exit""")
