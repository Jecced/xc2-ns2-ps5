# SPDX-License-Identifier: GPL-3.0-or-later
"""把跨命令缓冲的计数窗口接到原有提交、报告、回收路径。"""


def gpu(s,once):
    # 与普通批提交分开计时。锁等待和驱动调用均统计在分段回放之内。
    key="""        std::lock_guard<std::mutex> lk(g->dev->queue_mutex());
        r = vkQueueSubmit2(g->dev->queue(), 1, &si, VK_NULL_HANDLE);"""
    s=once(s,key,"""        using Clock=std::chrono::steady_clock;
        const auto enter=Clock::now();
        std::unique_lock<std::mutex> lk(g->dev->queue_mutex());
        const auto locked=Clock::now();
        r = vkQueueSubmit2(g->dev->queue(), 1, &si, VK_NULL_HANDLE);
        const auto submitted=Clock::now();
        lk.unlock();
        s->xc_frame.cost.wait+=std::chrono::duration_cast<std::chrono::nanoseconds>(locked-enter).count();
        s->xc_frame.cost.submit+=std::chrono::duration_cast<std::chrono::nanoseconds>(submitted-locked).count();""")
    a=s.index("    VkMemoryBarrier2 mb",s.index("bool split_flush(Frame& f) {"))
    b=s.index("    s->cb = cb;",a)
    assert "vkCmdPipelineBarrier2(cb, &di);" in s[a:b]
    s=s[:a]+"""    if (s->xc_frame.keep) ++s->xc_frame.cost.tracked;
    else memory_barrier(cb);
"""+s[b:]
    # 新缓冲已成功申请并开始录制，才能结束旧缓冲的查询。
    key="bool split_flush(Frame& f) {"
    s=once(s,key,"void xc_query_pause(VkCommandBuffer);\nvoid xc_query_resume(VkCommandBuffer);\n"+key)
    # 将旧缓冲的末尾时间戳放在查询暂停之后。
    key="    if(s->xc_frame.adaptive || s->xc_frame.probe) {\n        vkCmdResetQueryPool(old"
    s=once(s,key,"    xc_query_pause(old);\n"+key)
    key="    s->cb = cb;\n    f.cb = cb;"
    return once(s,key,"    xc_query_resume(cb);\n"+key)


def replay(s,once):
    # 绘制完成后再断开长通道。所有附件在原始路径都 STORE，重开时按现有布局 LOAD。
    # 避免从准备绘制的中间切走，例如提前深度通道、间接绘制或四边形展开。
    key="void run_list(const CmdList& list, int depth) {"
    s=once(s,key,"""inline void xc_after_draw() {
    if (!xc::flow::current || xc::flow::current->policy.guarded) return;
    const auto& sample=*xc::flow::current;
    const auto interval=sample.policy.step(sample.cuts);
    if (interval<=0 || g_split_since<uint64_t(interval)) return;
    static const bool force=nxrt::config_get_bool("nvn","xc_query_parts",true) &&
        nxrt::config_get_bool("nvn","xc_exact_parts",true);
    if (!force || sample.cuts>=sample.policy.cap || g_trace || g_xfb_active || g_dbg_depth ||
        mirror_capture_on() || g_xc_scene_copy.pending) return;
    if (P.open) end_pass(true);
    else split_maybe(true);
}

""" + key)
    for name,fn in (("DrawArrays","arrays"),("DrawElements","elements"),("DrawIndirect","indirect"),("DrawXfb","xfb")):
        call=f"case Op::{name}: do_draw_{fn}(r.payload<P_{name}>());"
        s=once(s,call,call+" xc_after_draw();")
    key="void split_maybe(bool after_query) {"
    s=once(s,key,'#include "query_parts.inc"\n'+key)
    key="    flush_pending_reports();\n    RsScope rs_split(kRsSplit);"
    s=once(s,key,"""    if (P.open) return;
    if ((g_occ_active>=0 || g_cw[0].active>=0 || g_cw[1].active>=0) &&
        (explicit_n<=0 || sample.policy.guarded || !xc_queries.ready())) { ++sample.queryWaits; return; }
    sample.keep=xc::flow::keepWrites(sample.policy.tracked && explicit_n>0,!after_query,
        g_tracked,!g_pending.empty(),g_pending_write_mem,mirror_capture_on());
"""+key)
    # 同一队列上的依赖跟踪跨命令缓冲保留。切换布局、下次附件冲突或非绘制操作时沿用原屏障。
    key="    g_pending.clear();        // the barrier that starts the new part covers these writes"
    s=once(s,key,"    if (!sample.keep) g_pending.clear();")
    key="void replay_begin_submit(Frame& f) {"
    s=once(s,key,"""void xc_query_pause(VkCommandBuffer cb) { xc_queries.pause(cb); }
void xc_query_resume(VkCommandBuffer cb) { xc_queries.resume(cb); }

"""+key)
    # 结束的是当前物理分段。原逻辑槽在报告前仍代表第一段。
    key="vkCmdEndQuery(F->cb, g_occ_pool, static_cast<uint32_t>(g_occ_active));"
    s=once(s,key,"xc_queries.end(F->cb,0);")
    key="vkCmdEndQuery(F->cb,g_occ_pool,static_cast<uint32_t>(g_occ_active));"
    s=once(s,key,"xc_queries.end(F->cb,0);\n                        xc_queries.discard(0);")
    key="vkCmdEndQuery(f.cb, g_occ_pool, static_cast<uint32_t>(g_occ_active));"
    s=once(s,key,"xc_queries.end(f.cb,0);\n        xc_queries.discard(0);")
    key="                    const uint32_t slot = g_occ_next++ % kOccSlots;"
    s=once(s,key,"                    xc_queries.chain[0].count=0;\n"+key)
    key="""    if (xfb) vkCmdEndQueryIndexedEXT(F->cb, w.pool, static_cast<uint32_t>(w.active), 0);
    else vkCmdEndQuery(F->cb, w.pool, static_cast<uint32_t>(w.active));"""
    s=once(s,key,"    xc_queries.end(F->cb,xfb ? 2 : 1);")
    key="cw_end_query(cw, !gen); cw.active = -1; split_maybe(true);"
    s=once(s,key,"cw_end_query(cw, !gen); xc_queries.discard(gen ? 1 : 2); cw.active = -1; split_maybe(true);")
    key="        cw_end_query(g_cw[k], k == 1);"
    s=once(s,key,key+"\n        if (g_cw[k].active>=0) xc_queries.discard(k+1);")
    key="                        if (p.address) report_from_query(p.address, rep.timestamp, cw.pool, cw.last, &cw == &g_cw[1]);"
    s=once(s,key,key+"\n                        xc_queries.chain[&cw==&g_cw[1] ? 2 : 1].count=0;")
    key="    g_reports[address] = kReportUnknown;   // the query result lands on the GPU"
    s=once(s,key,key+"""
    const unsigned kind=qp==g_occ_pool ? 0 : qp==g_cw[0].pool ? 1 : 2;
    if(query>=0 && xc_queries.chain[kind].count) {
        flush_pending_reports_if_overlaps(address,16);
        flush_write_mem_barrier();
        const auto dst=resolve_buffer(address,16);
        if(!dst.ok) { NXLOG_W("xc2.query","report target unavailable"); return; }
        replay_tsr_cache_clear();
        gpu_wrote(address,16,kWriteUpdate);
        xc_queries.sum(kind,unsigned(query),timestamp,false);
        const VkBufferCopy region{XcQueries::result,dst.offset,16};
        vkCmdCopyBuffer(F->cb,xc_queries.scratch.buffer,dst.buffer,1,&region);
        memory_barrier(F->cb);
        for(auto& mask:g_ubo_dirty_mask) mask=0xFFFF;
        g_dirty|=kDescUbo;
        ++xc::flow::current->reported[kind];
        return;
    }""")
    s=once(s,"void replay_abort_submit() {","void replay_abort_submit() {\n    xc_queries.clear();")
    key="    if (g_occ_pool) vkDestroyQueryPool(vkdev(), g_occ_pool, nullptr);"
    return once(s,key,"    xc_queries.destroy();\n"+key)
