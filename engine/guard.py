"""围栏超时后保留在途资源，不从监控线程调用驱动。"""


def guard(s, once):
    s = '#include "flight.hpp"\nextern "C" void xc3n2_ps5_frame_heartbeat(void);\n' + s
    s = once(s, '    struct Slot {','    struct Slot {\n        Buffer pending_capture{};')
    s = once(s, '        for (auto& s : slots) {','''        for (auto& s : slots) {
            if (s.pending_capture) dev->destroy_buffer(s.pending_capture);''')
    s = once(s, '    Impl::Slot& slot = s.slots[s.cur_slot];\n    for (;;) {','''    Impl::Slot& slot = s.slots[s.cur_slot];
    auto& flight=xc::ps5::flight;
    flight.begin(s.frame_number,xc3n2_ps5_frame_heartbeat);
    flight.stage="slot_fence";
    for (;;) {''')
    s = once(s,'        if (fr == VK_TIMEOUT) continue;', '''        if (fr == VK_TIMEOUT) {
            ++flight.timeouts;
            ++s.st.skipped;
            return false;
        }''')
    s = once(s,'    s.read_timestamps(slot);','''    if (slot.pending_capture) {
        s.dev->destroy_buffer(slot.pending_capture);
        slot.pending_capture={};
    }
    s.read_timestamps(slot);
    flight.stage="acquire";''')
    s = once(s, 's.swapchain, 2000000000ull, slot.acquire','s.swapchain, 250000000ull, slot.acquire')
    s = once(s,'            ++timeouts;', '''            ++timeouts;
            ++flight.timeouts;
            ++s.st.skipped;
            return false;''')
    s = once(s, '    vkResetFences(s.vk(),', '    flight.stage="record";\n    vkResetFences(s.vk(),')
    s = once(s, '            submit_r = vkQueueSubmit2', '            xc::ps5::flight.stage="submit";\n            submit_r = vkQueueSubmit2')
    s = once(s, '        if (submit_r != VK_SUCCESS) {', '''        if (submit_r != VK_SUCCESS) {
            xc::ps5::flight.error=int(submit_r);''')
    s = once(s,'                fg.present(s);','                xc::ps5::flight.stage="present";\n                fg.present(s);')
    s = once(s,'            fg.base=xc::ps5::accepted(pr);','''            xc::ps5::flight.error=int(pr);
            xc::ps5::flight.stage="submitted";
            fg.base=xc::ps5::accepted(pr);''')
    s = once(s,'            if (wr == VK_TIMEOUT && !s.dev->device_lost()) continue;', '''            if (wr == VK_TIMEOUT && !s.dev->device_lost()) {
                ++xc::ps5::flight.timeouts;
                slot.pending_capture=cap;
                cap={};
                cap_ok=false;
                break;
            }''')
    return once(s,'            s.dev->destroy_buffer(cap);','            if (cap) s.dev->destroy_buffer(cap);')
