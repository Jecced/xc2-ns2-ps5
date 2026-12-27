# SPDX-License-Identifier: GPL-3.0-or-later
"""保持原有 GPU 资源生命周期。按提交携带采样，不跨帧猜测等待归属。"""


def sync(name, s, once, developer=False):
    s = '#include "gpu_wait.hpp"\n' + s
    if name == "api_device.cpp":
        if not developer: return s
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
    # 在提交调用处带上对应画面的节拍。重复展示没有新的视图，不能沿用该值。
    s = '#include "motion_plan.hpp"\n' + s
    slot = '\n    const auto measured_slot=xc::ps5::consume_slot(window,index);' if developer else ''
    scope = '            xc::ps5::MotionScope motion(span);\n'
    if developer: scope += '            xc::ps5::RenderSlotScope scope(measured_slot);\n'
    capture = ', measured_slot' if developer else ''
    key = '    NXFT("present.call");'
    s = once(s, key, key + '\n    const auto span=xc::ps5::planned_span.exchange(0,std::memory_order_relaxed);' + slot)
    key = '            present_on_render_thread(window, index);'
    s = once(s, key, scope + key)
    key = """    Ref<Window> keep = Ref<Window>::share(window);
    {
        std::lock_guard<std::mutex> lk(g->qmu);
        g->queue.push_back([keep, index] {
            auto release = on_exit"""
    return once(s, key, key.replace('[keep, index]', '[keep, index, span' + capture + ']')
                          .replace('            auto release', scope + '            auto release'))


def motion(s, once):
    """3.0.1 只在实际由显示队列限速的游玩帧校正主循环使用的步长。"""
    key = "        nxrt::fn_register(main_base + 0xba1320, host_vsync_period_301);"
    return '#include "motion_clock.hpp"\n#include "motion_plan.hpp"\n' + once(s, key, key + """
        if (fps==60 && main_base==0x7100000000ULL) {
            nxrt::hook_add_inline(main_base+0xbe517c,[](::Ctx* c,uint64_t,void*) {
                // 不改全局时间、其他线程和按键。未交接、菜单及剧情先丢弃上一段误差。
                const bool active=xc::ps5::boundary.release && !xc::ps5::game_paused &&
                                  !xc::ps5::in_event && !xc::ps5::ui_paused;
                auto& dt=c->v[0].f[0];
                const auto period=active ? xc::ps5::motion_period.load(std::memory_order_relaxed) : 0;
                const auto stamp=period ? std::chrono::duration_cast<std::chrono::nanoseconds>(
                    std::chrono::steady_clock::now().time_since_epoch()).count() : 0;
                const auto elapsed=xc::ps5::motion_interval.sample(dt,stamp);
                const auto filtered=xc::ps5::motion_clock.advance(elapsed,active);
                auto& plan=xc::ps5::motion_plan;
                const int waited=period ? xc::ps5::image_wait_us.exchange(-1,std::memory_order_relaxed) : -1;
                dt=plan.advance(elapsed,filtered,period,waited);
                xc::ps5::planned_span.store(plan.current,std::memory_order_relaxed);
            });
        }""")


def turns(name, s, once):
    """隔离运行的按键测试才发布时钟，正式版不插入任何采样入口。"""
    if name == 'xc2_live_input.cpp':
        s = '#include "turn_clock.hpp"\n' + s
        start = '        const auto start = std::chrono::steady_clock::now();'
        s = once(s, start, start + '\n        xc::turn::arm();')
        for args, x in [('e.x, e.y', 'e.x'), ('0, 0', '0')]:
            key = f'                src->stick(0, e.stick == 1, {args});'
            s = once(s, key, key + f'\n                if (e.stick==1) xc::turn::stick.store({x});')
    elif name == 'xc2_frame_rate.cpp':
        s = '#include "turn_clock.hpp"\n' + s
        key = 'if (lr==mb+0xb865bc) gate.sample(step);'
        s = once(s, key, """if (lr==mb+0xb865bc) {
        gate.sample(step);
        xc::turn::step.store(step,std::memory_order_relaxed);
        xc::turn::mark(xc::turn::Point::step);
    }""")
        for key, phase in [('gate.begin();', 'begin'), ('nxrt::play::frame_boundary_tick();', 'paced')]:
            s = once(s, key, key + f'\n        xc::turn::mark(xc::turn::Point::{phase});')
    elif name == 'vk_renderer.cpp':
        s = '#include "turn_capture.hpp"\n' + s
        for key, insert in [
            ('    xc::ps5::PaceTrace trace;', '    xc::turn::TurnProbe turns;'),
            ('        Buffer pending_capture{};', '        xc::turn::Readback turn_slot;'),
            ('            if (s.pending_capture) dev->destroy_buffer(s.pending_capture);',
             '            s.turn_slot.destroy(dev);'),
            ('    s.trace.mark(1);', '    s.turns.reclaim(s.dev,slot.turn_slot);'),
            ('    s.fg.observe(s.info.has_scene_vp ? s.info.scene_vp : nullptr);',
             '    if (!s.headless) s.turns.note(s,s.info.has_scene_vp ? s.info.scene_vp : nullptr);'),
            ('    fg.begin(s,slot.cmd,t.image);',
             '    if (!s.headless) s.turns.sample(s,slot.turn_slot,slot.cmd,t.image);'),
            ('        s.trace.end(s.frame_number,s.cur_slot,s.cur_image,fg.base && !xc::ps5::repeat);',
             '        s.turns.end(fg.base,fg.sent,xc::ps5::repeat);'),
        ]:
            s = once(s, key, key + '\n' + insert)
    return s


def renderer(s, once, developer=False):
    s = once(s, '#include "present.hpp"', '#include "present.hpp"\n#include "pace_trace.hpp"')
    s = once(s, "    xc::ps5::Present fg;", """    xc::ps5::Present fg;
    xc::ps5::PaceTrace trace;""")
    s = once(s, '    flight.stage="slot_fence";', """    flight.stage="slot_fence";
    s.trace.begin();""")
    s = once(s, "    if (slot.pending_capture) {", """    s.trace.mark(1);
    if (slot.pending_capture) {""")
    for stage, i in [("acquire", 2), ("record", 3)]:
        key = f'    flight.stage="{stage}";'
        s = once(s, key, key + f"\n    s.trace.mark({i});")
    for i, key in enumerate(("    if (s.overlay) {", "    s.info.scene_depth_view = VK_NULL_HANDLE;",
                             "    const bool capturing = s.cap_pending.load", "    vkEndCommandBuffer(slot.cmd);",
                             "    VkSemaphoreSubmitInfo waits[4] = {};", "    uint64_t present_id = 0;",
                             "    VkResult submit_r = VK_ERROR_DEVICE_LOST;"), 9):
        s = once(s, key, f"    s.trace.mark({i});\n" + key)
    # 成功提交到送显之间只更新原子标记并准备栈上的参数。出错先解锁。
    s = once(s, """        if (!skip_submit) {
            std::lock_guard<std::mutex> lk(s.dev->queue_mutex());""", """        std::unique_lock<std::mutex> output_lock(s.dev->queue_mutex(),std::defer_lock);
        if (!skip_submit) {
            s.trace.mark(4);
            output_lock.lock();
            s.trace.mark(5);""")
    submit = "            submit_r = vkQueueSubmit2(s.dev->queue(), 1, &si, slot.fence);"
    s = once(s, submit, submit + """
            s.trace.mark(6);
            if (submit_r != VK_SUCCESS || s.headless) output_lock.unlock();""")
    s = once(s, """                std::lock_guard<std::mutex> lk(s.dev->queue_mutex());
                xc::ps5::flight.stage="present";""", """                xc::ps5::flight.stage="present";""")
    s = once(s, """                fg.present(s);
                pr = vkQueuePresentKHR(s.dev->queue(), &pi);""", """                fg.present(s);
                s.trace.mark(7);
                pr = vkQueuePresentKHR(s.dev->queue(), &pi);
                output_lock.unlock();
                s.trace.mark(8);""")
    s = once(s, "    if (!s.headless) fg.end();", """    if (!s.headless) {
        s.trace.end(s.frame_number,s.cur_slot,s.cur_image,fg.base && !xc::ps5::repeat);
        fg.end();
    }""")
    if developer: return s
    # 两个版本共享单次加锁的提交逻辑。正式版连计时调用和存储都不生成。
    return ''.join(line for line in s.splitlines(keepends=True)
                   if not line.lstrip().startswith(('s.trace.', 'xc::ps5::PaceTrace trace;', '#include "pace_trace.hpp"')))
