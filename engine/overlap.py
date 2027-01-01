# SPDX-License-Identifier: GPL-3.0-or-later
"""只改固定版本的 NVN 适配层，生成时检查每个锚点。"""


def apply(name,s,once):
    if name in ("nvn_gpl.cpp","nvn_texprep.cpp"):
        return scheduling(name,s,once)
    if name not in ("nvn_gpu.cpp","nvn_replay.cpp","api_device.cpp"):
        return s
    s='#include "overlap.hpp"\n#include "detail_log.hpp"\n'+s
    if name=="api_device.cpp":
        s=once(s,"namespace be::gpu { bool mirror_capture_on(); }",
               "namespace be::gpu { bool mirror_capture_on(); void xc_join_present(); }")
        key="    if (slot_serial && wait_on) be::gpu::wait_serial(slot_serial, UINT64_MAX);"
        return once(s,key,key+"""
    xc::flow::wait_us.store(uint32_t(std::chrono::duration_cast<std::chrono::microseconds>(
        GuestNvnProf::clk::now()-t0).count()),std::memory_order_relaxed);\n    be::gpu::xc_join_present();""")
    if name=="nvn_replay.cpp":
        s='#include "scene.hpp"\n'+plan(s,once)
        return once(s,"    ++g_split_since;", """    if (xc::flow::current) ++xc::flow::current->draws;
    ++g_split_since;""")
    s='#include "metrics.hpp"\n'+s
    s=once(s,"    bool timed = false;", """    xc::flow::Sample xc_frame;
    bool timed = false;""")
    s=once(s,"    bool aborted = false;", """    s.xc_frame={serial,xc::flow::now(),xc::ps5::render_extent.load(std::memory_order_relaxed)};
    static const bool xc_auto=nxrt::config_get_bool("nvn","xc_adaptive_parts",true) &&
        nxrt::config_get_int("nvn","split_draws",-1)<0;
    s.xc_frame.adaptive=xc_auto && s.timed &&
        xc::flow::planner.ready(s.xc_frame,s.xc_frame.begin);
    xc::flow::current=&s.xc_frame;
    const auto xc_end=on_exit([] { xc::flow::current=nullptr; });
    bool aborted = false;""")
    s=once(s,"    if (g->gpool && !aborted)", """    s.xc_frame.replay=uint32_t(xc::flow::now()-s.xc_frame.begin);
    s.xc_frame.extent=xc::ps5::render_extent.load(std::memory_order_relaxed);
    if (g->gpool && !aborted)""")
    key="            g->ctr.gpu_busy_ns.fetch_add(static_cast<uint64_t>(ns), std::memory_order_relaxed);"
    s=once(s,key,key+"""
            const auto& sample=s.xc_frame;
            if (sample.adaptive && sample.cuts) {
                uint64_t stamps[2*xc::flow::maxCuts+2]{ts[0]};
                const uint32_t first=3*kSlots+idx*xc::flow::maxCuts;
                stamps[1+2*sample.cuts]=ts[1];
                if(vkGetQueryPoolResults(g->dev->device(),g->qpool,first,2*sample.cuts,
                    sizeof(stamps)-16,stamps+1,sizeof(uint64_t),VK_QUERY_RESULT_64_BIT)==VK_SUCCESS)
                    xc::flow::planner.learn(sample,stamps,g->dev->properties().limits.timestampPeriod);
            }
            if (xc::flow::collect(s.xc_frame,uint64_t(ns/1000.))) {
                const auto& w=xc::flow::latest;
                xc::flow::planner.observe(w,xc::flow::published);
                if (sample.adaptive) {
                    XC_DETAIL_I("xc2.parts","serial=%llu cuts=%u draws=%u ends=%u,%u,%u,%u,%u,%u",
                        (unsigned long long)sample.serial,sample.cuts,sample.draws,
                        sample.edges[0],sample.edges[1],sample.edges[2],sample.edges[3],sample.edges[4],sample.edges[5]);
                }
                XC_DETAIL_I("xc2.flow","serial=%llu..%llu height=%u replay_us=%u gpu_us=%u draws=%u cuts=%u early=%u saved=%u barriers=%u",
                    (unsigned long long)w.first,(unsigned long long)w.last,unsigned(w.extent),
                    unsigned(w.replay/w.n),unsigned(w.gpu/w.n),unsigned(w.draws/w.n),w.cuts,w.early,w.saved,w.barriers);
            }""")
    return overlap_present(split_storage(s,once),once)

def split_storage(s,once):
    s='#include <stdexcept>\n'+s
    s=once(s,"    xc::flow::Sample xc_frame;", """    xc::flow::Sample xc_frame;
    xc::flow::Parts<VkCommandBuffer> xc_parts;""")
    s=once(s,"\n    s.pro_next = 0;\n", "\n    s.pro_next = 0;\n    s.xc_parts.reset();\n")
    s=once(s,"            if (s.cb) vk_gauge_command_buffers().sub(1);","""            if (s.cb) vk_gauge_command_buffers().sub(1);
            for (auto cmd:s.xc_parts.spare) if (cmd) vk_gauge_command_buffers().sub(1);""")
    # 不能在第一段已入队后再申请下一段。申请或开始失败时保留仍在录制的原缓冲。
    a=s.index("    VkCommandBufferAllocateInfo ai",s.index("bool split_flush(Frame&"))
    b=s.index("    VkMemoryBarrier2 mb",a)
    s=s[:a]+"""    s->xc_parts.commit(old);
    if(s->xc_frame.adaptive) {
        vkCmdWriteTimestamp(cb,VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,g->qpool,partQuery+1);
        xc::flow::planner.submitted(s->xc_frame,xc::flow::latest,xc::flow::now());
    }
    ++s->xc_frame.cuts;
"""+s[b:]
    s=once(s,"    if (vkEndCommandBuffer(old) != VK_SUCCESS) return false;", """
    auto cb=s->xc_parts.prepare([&]() -> VkCommandBuffer {
        VkCommandBufferAllocateInfo ai={VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        ai.commandPool=s->pool;
        ai.level=VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        ai.commandBufferCount=1;
        VkCommandBuffer value=VK_NULL_HANDLE;
        if(vkAllocateCommandBuffers(g->dev->device(),&ai,&value)!=VK_SUCCESS) return VK_NULL_HANDLE;
        vk_gauge_command_buffers().add(1);
        return value;
    },[](VkCommandBuffer next) {
        VkCommandBufferBeginInfo bi={VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        bi.flags=VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        return vkBeginCommandBuffer(next,&bi)==VK_SUCCESS;
    });
    if(!cb) return false;
    const uint32_t partQuery=3*kSlots+2*(uint32_t(s-g->slots)*xc::flow::maxCuts+s->xc_frame.cuts);
    if(s->xc_frame.adaptive) {
        vkCmdResetQueryPool(old,g->qpool,partQuery,2);
        vkCmdWriteTimestamp(old,VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,g->qpool,partQuery);
    }
    if(vkEndCommandBuffer(old)!=VK_SUCCESS) throw std::runtime_error("cannot close draw part");""")
    a=s.index('        NXLOG_E(kTag, "split submit failed')
    b=s.index("    }",a)
    s=s[:a]+'        throw std::runtime_error("cannot submit draw part");\n'+s[b:]
    # 仅录制异常才排空队列，正常路径始终由尾段信号回收整个槽。
    return once(s,"        replay_abort_submit();", """        if(s.xc_parts.used && !g->dev->device_lost()) {
            std::lock_guard<std::mutex> lk(g->dev->queue_mutex());
            g->dev->note_device_lost(vkQueueWaitIdle(g->dev->queue()),"abort draw parts");
        }
        replay_abort_submit();""")

def plan(s,once):
    # 新的主命令缓冲不继承动态状态。即使分段前后连续画同一种图元，首绘也
    # 必须重新设置拓扑、图元重启和顶点步幅。保留来宾状态与本帧的资源跟踪。
    split="    if (!split_flush(*F)) return;"
    s=once(s,split,split+"""
    g_topo = VK_PRIMITIVE_TOPOLOGY_MAX_ENUM;
    g_restart_valid = false;
    g_vb_bound_in_cb = false;
    g_bound_pipeline = VK_NULL_HANDLE;
    g_pushed0.cb = VK_NULL_HANDLE;
    g_sets_cb = VK_NULL_HANDLE;
    static unsigned xc_splits = 0;
    if (++xc_splits <= 2 || xc_splits % 12000 == 0)
        NXLOG_I(kTag, "xc2.split: new buffer count=%u draws=%llu",xc_splits,
                static_cast<unsigned long long>(g_split_since));""")
    key='    static const int64_t n = nxrt::config_get_int("nvn", "split_draws", 0);'
    return once(s,key,"""
    if (!F || !xc::flow::current || g_trace || g_xfb_active || g_occ_active>=0 ||
        g_cw[0].active>=0 || g_cw[1].active>=0 || g_dbg_depth || g_split_since<1) return;
    static const int cap=int(std::clamp<int64_t>(nxrt::config_get_int("nvn","xc_parts",xc::flow::maxCuts),0,xc::flow::maxCuts));
    static const int64_t explicit_n=nxrt::config_get_int("nvn","split_draws",-1);
    auto& sample=*xc::flow::current;
    if(explicit_n<0 && (g_split_since<64 || int(sample.cuts)>=cap ||
        xc::ps5::in_event.load(std::memory_order_relaxed) || xc::ps5::ui_paused.load(std::memory_order_relaxed))) return;
    if(explicit_n>=0 && sample.cuts>=2) return;
    const auto t=xc::flow::now();
    const int64_t n=explicit_n>=0 ? explicit_n : sample.adaptive ?
        xc::flow::planner.decide(xc::flow::latest,sample,t) :
        (g_split_since<400 ? 0 : xc::flow::cutAfter(xc::flow::latest,sample,t-xc::flow::published,cap));""")

def overlap_present(s,once):
    s=once(s,'void present(Window* window, int index) {',"""
void xc_join_present() {
    if (!g || on_render_thread() || !xc::flow::lead.take()) return;
    nxrt::HitchTimer ht(nxrt::kHpGameBackpressure);
    std::unique_lock<std::mutex> lk(g->pmu);
    g->pcv.wait(lk, [] { return g->presents_pending<=1 || g->dev->device_lost(); });
}

void present(Window* window, int index) {""")
    # 提前要求刷新本帧命令，无需等到图像请求入队。绝不把 GPU 完成值改成已录制值。
    key='        NXFT("present.backpressure");'
    s=once(s,key,"""        static const bool late=nxrt::config_get_bool("nvn","xc_late_present",true);
        const bool overlap=late && ahead==1 && !xc::ps5::in_event.load(std::memory_order_relaxed)
            && !xc::ps5::ui_paused.load(std::memory_order_relaxed);
        if(overlap) want_flush(g->reserved.load());
"""+key)
    return once(s,"        g->pcv.wait(lk, [] { return g->presents_pending < ahead; });","""        if(!xc::flow::lead.reserve(ahead,g->presents_pending,overlap))
            g->pcv.wait(lk, [] { return g->presents_pending < ahead; });""")

def scheduling(name,s,once):
    s='#include "overlap.hpp"\n'+s
    if name=="nvn_gpl.cpp":
        key="            if (!g_exact_q.empty() || (g_hot_q.empty() && !g_pre_q.empty())) {"
        return once(s,key,"""            if (xc::flow::defer(g_running,!g_exact_q.empty() || !g_hot_q.empty() || !g_pre_q.empty())) {
                g_cv.wait_for(lk,std::chrono::milliseconds(8));
                continue;
            }
"""+key)
    # 计数由现有队列锁保护，不增加锁顺序。积压时放开所有线程。
    s=once(s,"void worker_main() {","static unsigned xc_busy=0;\nvoid worker_main() {")
    key="        Job job = std::move(s.q.front());"
    s=once(s,key,"""        if (xc::flow::defer(xc_busy,s.q.size()>=4)) {
            s.cv_work.wait_for(lk,std::chrono::milliseconds(4));
            continue;
        }
"""+key)
    s=once(s,"        e.st = Entry::Running;","        ++xc_busy;\n        e.st = Entry::Running;")
    return once(s,"        lk.lock();\n        if (oom) {","""        lk.lock();
        --xc_busy;
        if(!s.q.empty()) s.cv_work.notify_one();
        if (oom) {""")
