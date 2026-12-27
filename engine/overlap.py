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
        s='#include "scene.hpp"\n'+tracked(fast_draw(plan(s,once),once),once)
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
    s=once(s,key,key+"""
            if (xc::flow::collect(s.xc_frame,uint64_t(ns/1000.))) {
                const auto& w=xc::flow::latest;
                XC_DETAIL_I("xc2.flow","serial=%llu..%llu height=%u replay_us=%u gpu_us=%u draws=%u cuts=%u early=%u saved=%u barriers=%u",
                    (unsigned long long)w.first,(unsigned long long)w.last,unsigned(w.extent),
                    unsigned(w.replay/w.n),unsigned(w.gpu/w.n),unsigned(w.draws/w.n),w.cuts,w.early,w.saved,w.barriers);
            }""")
    return query_parts(overlap_present(split_storage(s,once),once),once)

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
    key='    static const int64_t n = nxrt::config_get_int("nvn", "split_draws", 0);'
    return once(s,key,"""
    if (!F || !xc::flow::current || g_trace || g_xfb_active || g_occ_active>=0 ||
        g_cw[0].active>=0 || g_cw[1].active>=0 || g_dbg_depth || xc::flow::current->cuts>=2) return;
    static const int cap=int(std::clamp<int64_t>(nxrt::config_get_int("nvn","xc_parts",2),0,2));
    static const int64_t explicit_n=nxrt::config_get_int("nvn","split_draws",-1);
    if(explicit_n<0 && (g_split_since<400 || !cap || xc::ps5::in_event.load(std::memory_order_relaxed))) return;
    const int64_t n=explicit_n>=0 ? explicit_n :
        xc::flow::cutAfter(xc::flow::latest,*xc::flow::current,xc::flow::now()-xc::flow::published,cap);""")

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

def fast_draw(s,once):
    key="    set_dynamic_state(g_dirty, topo, indexed, index_type);"
    return once(s,key,"""
    static const bool xc_fast=nxrt::config_get_bool("nvn","xc_fast",true) &&
        nxrt::config_get_str("nvn","hot_state_file","").empty();
    static xc::flow::Repeat xc_run;
    static const ShaderInfo* xc_fs=nullptr;
    static VkPipeline xc_last=VK_NULL_HANDLE;
    static int xc_index=-1;
    const int xc_kind=indexed ? index_type : -1;
    const bool same=xc_fast && !g_trace && !g_xfb_active && !g_earlyz_pending &&
        !(g_dirty & ~(kDesc|kDescUbo|kVb)) && g_bound_dyn.cb==F->cb &&
        g_topo==topo && g_restart_valid && !g_restart && !S.prim_restart &&
        xc_fs==S.stage[kFragment] && xc_last==g_pipe && xc_index==xc_kind;
    bool verify=false;
    if (xc_run.fast(same,verify)) {
        if(xc::flow::current) ++xc::flow::current->saved;
    } else {
        unsigned char previous[sizeof g_bound_dyn];
        if(verify) std::memcpy(previous,&g_bound_dyn,sizeof previous);
        set_dynamic_state(g_dirty,topo,indexed,index_type);
        if(verify) {
            xc_run.checked(!std::memcmp(previous,&g_bound_dyn,sizeof previous) &&
                           !g_restart && g_topo==topo);
            if(!xc_run.allowed) NXLOG_W(kTag,"draw state differs, restoring full path");
        }
    }
    xc_fs=S.stage[kFragment];
    xc_last=g_pipe;
    xc_index=xc_kind;""")

def query_parts(s,once):
    for a,b in [
        ("uint64_t ts[2] = {0, 0};","uint64_t ts[6]{};"),
        ("const uint32_t idx = static_cast<uint32_t>(&s - g->slots) * 2;",
         "const uint32_t idx = static_cast<uint32_t>(&s - g->slots) * 6;"),
        ("g->qpool, idx, 2, sizeof ts", "g->qpool, idx, 2+2*s.xc_parts.used, sizeof ts"),
        ("const double ns = static_cast<double>(ts[1] - ts[0])", "const double ns = double(xc::flow::activeTicks(ts,1+s.xc_parts.used))"),
        ("const uint32_t qi = static_cast<uint32_t>(&s - g->slots) * 2;", "const uint32_t qi = static_cast<uint32_t>(&s - g->slots) * 6;"),
        ("g->qpool, qi, 2);", "g->qpool, qi, 6);"),
        ("g->qpool, qi + 1);", "g->qpool, qi + s.xc_parts.used*2 + 1);"),
        ("qi.queryCount = kSlots * 2;", "qi.queryCount = kSlots * 6;"),
        ("    if(!cb) return false;\n    if(vkEndCommandBuffer(old)", """    if(!cb) return false;
    if(g->qpool) {
        const uint32_t qi=uint32_t(s-g->slots)*6+2*s->xc_parts.used;
        vkCmdWriteTimestamp(old,VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,g->qpool,qi+1);
        vkCmdWriteTimestamp(cb,VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,g->qpool,qi+2);
    }
    if(vkEndCommandBuffer(old)""")]:
        s=once(s,a,b)
    return s


def tracked(s,once):
    # 保留阶段与读写掩码。布局未知、反馈、别名或超出小表时仍用整块屏障。
    key="            vkCmdPipelineBarrier2(F->cb, &di);\n            g_pending.clear();"
    s=once(s,key,"""            static const bool fine=nxrt::config_get_bool("nvn","xc_scoped",true);
            VkImageMemoryBarrier2 images[4];
            unsigned count=0;
            if(xc::flow::scoped(fine,unsigned(g_pending.size()),g_tracked,g_pass_unsafe)) {
                for(const auto& w:g_pending) {
                    auto* t=w.tex.get();
                    if(!t || w.layout!=VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL ||
                       tex_layout(t)!=w.layout || tex_aspect(t)!=VK_IMAGE_ASPECT_COLOR_BIT) break;
                    const auto img=tex_image(t);
                    if(!img) break;
                    bool duplicate=false;
                    for(unsigned i=0;i<count;i++) duplicate|=images[i].image==img;
                    if(duplicate) break;
                    auto& b=images[count++];
                    b={VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
                    b.srcStageMask=mb.srcStageMask; b.dstStageMask=mb.dstStageMask;
                    b.srcAccessMask=mb.srcAccessMask; b.dstAccessMask=mb.dstAccessMask;
                    b.oldLayout=b.newLayout=w.layout;
                    b.srcQueueFamilyIndex=b.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;
                    b.image=img;
                    b.subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT,0,VK_REMAINING_MIP_LEVELS,0,VK_REMAINING_ARRAY_LAYERS};
                }
                if(count && count==g_pending.size()) {
                    di.memoryBarrierCount=0; di.pMemoryBarriers=nullptr;
                    di.imageMemoryBarrierCount=count; di.pImageMemoryBarriers=images;
                    if(xc::flow::current) ++xc::flow::current->barriers;
                }
            }
"""+key)
    return once(s,"    end_pass();\n    memory_barrier(F->cb);   // the section's writes",
                "    if(!end_pass()) memory_barrier(F->cb);   // the section's writes")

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
