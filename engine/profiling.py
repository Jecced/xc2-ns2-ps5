# SPDX-License-Identifier: GPL-3.0-or-later
"""复用原有帧计时和围栏。五项等待与运行时的 guestWait 使用同一次计时。"""


def apply(path, s, once):
    name = path.name
    if name == "gauge.h" and path.parent.name == "nxrt":
        return once(s, "    kHpCount", """    kHpSleep, kHpWaitSync, kHpArbitrate, kHpProcessKey, kHpAddress,
    kHpCount""")
    if name == "gfx.h" and path.parent.name == "nxrt":
        return once(s, "    bool timestamps_supported() const",
                    "    uint32_t xc_timestamp_bits() const { return timestamp_valid_bits_; }\n    bool timestamps_supported() const")
    if name == "svc.cpp" and path.parent.name == "kernel":
        return once(s, "        else if (number == 0x0B || number == 0x18 || number == 0x1A || number == 0x1C || number == 0x34) hitch_phase_add(kHpGameWait, d);",
                    """        else {
            int phase;
            switch (number) {
                case 0x0B: phase=kHpSleep; break;
                case 0x18: phase=kHpWaitSync; break;
                case 0x1A: phase=kHpArbitrate; break;
                case 0x1C: phase=kHpProcessKey; break;
                case 0x34: phase=kHpAddress; break;
                default: return;
            }
            hitch_phase_add(kHpGameWait,d);
            hitch_phase_add(phase,d);
        }""")
    if name == "nvn_gpu.cpp":
        # 第一组命令的序言若存在，上传会先于主缓冲执行，在序言头另写一次时间戳。
        s = once(s, "    bool timed = false;", """    uint64_t xc_start_id{};
    bool xc_prologue{};
    bool timed = false;""")
        s = once(s, "qi.queryCount = kSlots * 2;", "qi.queryCount = kSlots * (3+2*xc::flow::fixedLimit);")
        # 后续分段才首次上传时，整帧起点仍是第一段主缓冲，不能用较晚的上传覆盖。
        s = once(s, "    s.pro_cur = c;", """    if (s.xc_start_id && !s.xc_prologue && !s.xc_parts.used) {
        const auto q=uint32_t(2*kSlots+(&s-g->slots));
        vkCmdResetQueryPool(c,g->qpool,q,1);
        vkCmdWriteTimestamp(c,VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,g->qpool,q);
        s.xc_prologue=true;
    }
    s.pro_cur = c;""")
        s = once(s, "    if (g->qpool) {", """    s.xc_start_id=0;
    s.xc_prologue=false;
    if (g->qpool) {
        if (xc::ps5::monitor.logging && !xc::ps5::home.paused.load())
            s.xc_start_id=xc::ps5::frame_gpu.start();""")
        s = once(s, "        replay_abort_submit();", """        xc::ps5::frame_gpu.close(false);
        s.xc_start_id=0;
        replay_abort_submit();""")
        key = "            const double ns = static_cast<double>(ts[1] - ts[0]) * g->dev->properties().limits.timestampPeriod;"
        return once(s, key, key+"""
            if (s.xc_start_id) {
                uint64_t first=ts[0];
                if (!s.xc_prologue || vkGetQueryPoolResults(g->dev->device(),g->qpool,
                        2*kSlots+idx/2,1,sizeof first,&first,sizeof first,VK_QUERY_RESULT_64_BIT)==VK_SUCCESS)
                    xc::ps5::frame_gpu.stamp(s.xc_start_id,false,first,
                        g->dev->xc_timestamp_bits(),g->dev->timestamp_period_ns());
            }""")
    if name == "nvn_present.cpp":
        s = '#include "frame_gpu.hpp"\n'+s
        s = once(s, '    NXFT("present");', """    NXFT("present");
    const auto xc_end_id=xc::ps5::frame_gpu.close(!again && !xc::ps5::home.paused.load());""")
        return once(s, "rend->end_frame(&pre);", """xc::ps5::frame_gpu.presenting=xc_end_id;
      rend->end_frame(&pre);
      xc::ps5::frame_gpu.presenting=0;""")
    if name == "vk_renderer.cpp":
        s = '#include "frame_gpu.hpp"\n'+s
        s = once(s, "        bool ts_pending = false;", "        uint64_t xc_end_id{};\n        bool ts_pending = false;")
        s = once(s, "        const uint32_t bits = 64;", """        xc::ps5::frame_gpu.stamp(s.xc_end_id,true,ts[1],dev->xc_timestamp_bits(),dev->timestamp_period_ns());
        const uint32_t bits = 64;""")
        return once(s, "        if (prefix) prefix->submitted = submit_r == VK_SUCCESS;", """        slot.xc_end_id=submit_r==VK_SUCCESS && prefix ? xc::ps5::frame_gpu.presenting : 0;
        if (prefix) prefix->submitted = submit_r == VK_SUCCESS;""")
    return s
