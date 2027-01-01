# SPDX-License-Identifier: GPL-3.0-or-later
"""只改固定版本的 NVN 适配层，生成时检查每个锚点。"""
import query_parts


def apply(name,s,once):
    if name in ("nvn_pipeline.h","nvn_pipeline.cpp","nvn_replay.cpp","nvn_gpu.cpp"):
        s=dynamic_ubo(name,s,once)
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
        s='#include "scene.hpp"\n'+query_parts.replay(query_edges(fast_state(stats(plan(s,once),once),once),once),once)
        return once(s,"    ++g_split_since;", """    if (xc::flow::current) ++xc::flow::current->draws;
    ++g_split_since;""")
    s='#include "metrics.hpp"\n'+s
    s=once(s,"    bool timed = false;", """    xc::flow::Sample xc_frame;
    bool timed = false;""")
    s=once(s,"    bool aborted = false;", """    s.xc_frame={serial,xc::flow::now(),xc::ps5::render_extent.load(std::memory_order_relaxed)};
    static const auto interval=nxrt::config_get_int("nvn","split_draws",xc::flow::defaultInterval);
    // 只在没有手动指定间隔、首段或上限时启用固定的双切点。
    // 用户明确指定 split_draws 时从首段开始等距提交，负数和零沿用原语义。
    static const bool preset=!nxrt::config_has("nvn","split_draws") &&
        !nxrt::config_has("nvn","xc_first_draws") && !nxrt::config_has("nvn","xc_parts") &&
        nxrt::config_get_bool("nvn","xc_query_parts",true) && nxrt::config_get_bool("nvn","xc_exact_parts",true);
    static const bool narrow=nxrt::config_get_bool("nvn","xc_track_parts",preset);
    static const bool timing=nxrt::config_get_bool("nvn","xc_time_parts",false);
    static const auto first=nxrt::config_get_int("nvn","xc_first_draws",preset ? 3200 : 0);
    static const auto maxParts=unsigned(std::clamp<int64_t>(nxrt::config_get_int("nvn","xc_parts",
        preset ? 2 : xc::flow::fixedLimit),0,xc::flow::fixedLimit));
    auto& policy=s.xc_frame.policy;
    policy={interval,narrow,false,0,maxParts,first};
#ifdef XC_DEVTOOLS
    // 专用静帧测试。只在整次回放开始时切换策略，正式构建不包含轮换逻辑。
    static const int sweep=int(nxrt::config_get_int("nvn","xc_part_sweep",0));
    if (sweep>=1 && sweep<=3 && interval>0) {
        static const uint64_t start=s.xc_frame.begin;
        const auto sec=(s.xc_frame.begin-start)/1000000;
        constexpr xc::flow::Policy cases[]={{400,false,true},{400,false},{400,true},{800,true},
            {1200,true},{1600,true},{2000,true},{2400,true},{3200,true}};
        constexpr xc::flow::Policy tails[]={{400,false,true},{400,false},{400,false,false,0,9},
            {800,true,false,0,4},{400,true,false,0,2,3000},{400,true,false,0,2,3200},
            {400,true,false,0,2,3400},{3600,true},{400,false,false,0,0}};
        const auto* table=sweep==3 ? tails : cases;
        const unsigned count=sweep==3 ? sizeof(tails)/sizeof(tails[0]) : sizeof(cases)/sizeof(cases[0]);
        const unsigned phase=sec<42 ? 0u : 1u+unsigned((sec-42)/(sweep==1?18:sweep==3?14:66));
        if (phase && sweep!=2 && phase<=2*count)
            policy=table[phase<=count ? phase-1 : 2*count-phase];
        else if (phase && sweep==2 && (phase==1 || phase==4)) policy=cases[0];
        policy.phase=phase;
        static unsigned last=~0u;
        if (last!=phase) {
            NXLOG_I("xc2.sweep","phase=%u interval=%lld tracked=%u guarded=%u cap=%u first=%lld",phase,
                (long long)policy.interval,unsigned(policy.tracked),unsigned(policy.guarded),policy.cap,(long long)policy.first);
            last=phase;
        }
    }
#endif
    static unsigned probe_serial=0;
    s.xc_frame.probe=timing && s.timed && policy.interval>0 && (++probe_serial%8==1);
    static const bool xc_auto=nxrt::config_get_bool("nvn","xc_adaptive_parts",true) &&
        nxrt::config_get_int("nvn","split_draws",xc::flow::defaultInterval)<0;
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
            auto& sample=s.xc_frame;
            if ((sample.adaptive || sample.probe) && sample.cuts) {
                uint64_t stamps[2*xc::flow::fixedLimit+2]{ts[0]};
                const uint32_t first=3*kSlots+idx*xc::flow::fixedLimit;
                stamps[1+2*sample.cuts]=ts[1];
                if(vkGetQueryPoolResults(g->dev->device(),g->qpool,first,2*sample.cuts,
                    sizeof(stamps)-16,stamps+1,sizeof(uint64_t),VK_QUERY_RESULT_64_BIT)==VK_SUCCESS) {
                    const auto nsPerTick=g->dev->properties().limits.timestampPeriod;
                    if(sample.adaptive) xc::flow::planner.learn(sample,stamps,nsPerTick);
                    else sample.cost.boundaries(stamps+1,sample.cuts,nsPerTick);
                }
            }
            if (xc::flow::collect(s.xc_frame,uint64_t(ns/1000.))) {
                const auto& w=xc::flow::latest;
                const auto interval=sample.policy.interval;
                if (interval<0) xc::flow::planner.observe(w,xc::flow::published);
                if (interval>0) {
                    const auto& c=w.cost;
                    XC_DETAIL_I("xc2.tail","phase=%u batches=%u records=%u slow=%u lock_ns=%llu call_ns=%llu",
                        w.phase,c.batches,c.records,c.slow,(unsigned long long)c.tailWait,(unsigned long long)c.tailSubmit);
                    XC_DETAIL_I("xc2.submit","phase=%u interval=%lld first=%lld cap=%u tracked=%u guarded=%u cuts=%u kept=%u lock_ns=%llu call_ns=%llu measured=%u edges=%u gap_ns=%llu overlap_ns=%llu",
                        w.phase,(long long)interval,(long long)sample.policy.first,sample.policy.cap,
                        unsigned(sample.policy.tracked),unsigned(sample.policy.guarded),w.cuts,c.tracked,
                        (unsigned long long)c.wait,(unsigned long long)c.submit,c.measured,c.edges,
                        (unsigned long long)c.gap,(unsigned long long)c.overlap);
                    const auto& e=sample.edges;
                    XC_DETAIL_I("xc2.fixed","draws=%u cuts=%u ends=%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u largest=%u query=%u other=%u resume=%u,%u,%u reports=%u,%u,%u discard=%u,%u,%u",
                        sample.draws,sample.cuts,e[0],e[1],e[2],e[3],e[4],e[5],e[6],e[7],e[8],e[9],e[10],e[11],e[12],e[13],e[14],e[15],
                        sample.largest,sample.queryWaits,sample.otherWaits,sample.continued[0],sample.continued[1],sample.continued[2],
                        sample.reported[0],sample.reported[1],sample.reported[2],sample.discarded[0],sample.discarded[1],sample.discarded[2]);
                }
                if (sample.adaptive) {
                    XC_DETAIL_I("xc2.parts","serial=%llu cuts=%u draws=%u ends=%u,%u,%u,%u,%u,%u",
                        (unsigned long long)sample.serial,sample.cuts,sample.draws,
                        sample.edges[0],sample.edges[1],sample.edges[2],sample.edges[3],sample.edges[4],sample.edges[5]);
                }
                XC_DETAIL_I("xc2.flow","serial=%llu..%llu height=%u replay_us=%u gpu_us=%u draws=%u cuts=%u early=%u saved=%u barriers=%u",
                    (unsigned long long)w.first,(unsigned long long)w.last,unsigned(w.extent),
                    unsigned(w.replay/w.n),unsigned(w.gpu/w.n),unsigned(w.draws/w.n),w.cuts,w.early,w.saved,w.barriers);
            }""")
    return query_parts.gpu(overlap_present(split_storage(s,once),once),once)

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
    if(s->xc_frame.adaptive || s->xc_frame.probe) {
        vkCmdWriteTimestamp(cb,VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,g->qpool,partQuery+1);
        if(s->xc_frame.adaptive) xc::flow::planner.submitted(s->xc_frame,xc::flow::latest,xc::flow::now());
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
    const uint32_t partQuery=3*kSlots+2*(uint32_t(s-g->slots)*xc::flow::fixedLimit+s->xc_frame.cuts);
    if(s->xc_frame.adaptive || s->xc_frame.probe) {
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
    if (sample.cuts && sample.cuts<=xc::flow::fixedLimit && explicit_n>0)
        sample.edges[sample.cuts-1]=sample.draws;
    sample.largest=std::max(sample.largest,uint32_t(g_split_since));
    static unsigned xc_splits = 0;
    if (++xc_splits <= 2 || xc_splits % 12000 == 0)
        NXLOG_I(kTag, "xc2.split: new buffer count=%u draws=%llu",xc_splits,
                static_cast<unsigned long long>(g_split_since));""")
    key='    static const int64_t n = nxrt::config_get_int("nvn", "split_draws", 0);'
    return once(s,key,"""
    if (!F || !xc::flow::current || g_split_since<1) return;
    auto& sample=*xc::flow::current;
    const int64_t explicit_n=sample.policy.step(sample.cuts);
    const int cap=int(explicit_n<0 ? std::min(xc::flow::maxCuts,sample.policy.cap) : sample.policy.cap);
    if(explicit_n<0 && (g_split_since<64 || int(sample.cuts)>=cap ||
        xc::ps5::in_event.load(std::memory_order_relaxed) || xc::ps5::ui_paused.load(std::memory_order_relaxed))) return;
    if(explicit_n>=0 && !xc::flow::fixedReady(explicit_n,g_split_since,sample.cuts,cap)) return;
    if (g_trace || g_xfb_active || g_dbg_depth) { ++sample.otherWaits; return; }
    const auto t=explicit_n<0 ? xc::flow::now() : 0;
    const int64_t n=explicit_n>=0 ? explicit_n : sample.adaptive ?
        xc::flow::planner.decide(xc::flow::latest,sample,t) :
        (g_split_since<400 ? 0 : xc::flow::cutAfter(xc::flow::latest,sample,t-xc::flow::published,cap));""")

def query_edges(s,once):
    # end_pass 在结束计数查询之前运行。部分连续查询会让所有中间通道错过提交机会。
    # 仅在原程序已结束查询的位置补查，不拆查询，不改变下一条计数指令或结果。
    s=once(s,"void split_maybe();","void split_maybe(bool after_query=false);")
    s=once(s,"void split_maybe() {","void split_maybe(bool after_query) {")
    s=once(s,"    if (!xc_fast_state()) invalidate_bound_state();",
           "    if (after_query || !xc_fast_state()) invalidate_bound_state();")
    key="    const int64_t explicit_n=sample.policy.step(sample.cuts);"
    s=once(s,key,key+"""
    if (after_query) {
        static const bool check=nxrt::config_get_bool("nvn","xc_query_edges",true);
        if (!check || explicit_n<=0) return;
    }""")
    key="                    if (g_occ_active >= 0) vkCmdEndQuery(F->cb, g_occ_pool, static_cast<uint32_t>(g_occ_active));"
    s=once(s,key,"""                    if (g_occ_active >= 0) {
                        vkCmdEndQuery(F->cb,g_occ_pool,static_cast<uint32_t>(g_occ_active));
                        g_occ_active=-1;
                        split_maybe(true);
                    }""")
    key="                    if (p.address) report_from_query(p.address, rep.timestamp, g_occ_pool, g_occ_last, false);"
    s=once(s,key,key+"\n                    split_maybe(true);")
    key="                        if (p.address) report_from_query(p.address, rep.timestamp, cw.pool, cw.last, &cw == &g_cw[1]);"
    s=once(s,key,key+"\n                        split_maybe(true);")
    key="if (cw.active >= 0) { end_pass(true); cw_end_query(cw, !gen); cw.active = -1; }"
    return once(s,key,key[:-1]+"split_maybe(true); }")

def dynamic_ubo(name,s,once):
    if name=="nvn_pipeline.h":
        return once(s,"struct ProgLayout {","struct ProgLayout {\n    uint32_t xc_dynamic_count=0;\n    uint8_t xc_slot[64]{};")
    if name=="nvn_gpu.cpp":
        # 关闭实验时不增加描述符池容量。
        key="    VkDescriptorPoolSize sizes[] = {"
        s=once(s,key,"""    static const bool xc_dynamic=nxrt::config_get_bool("nvn","xc_dynamic_ubo",true);
""" + key)
        key="        {VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER, 1u << 10},"
        s=once(s,key,key+"\n        {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 1u << 16},")
        return once(s,"ci.poolSizeCount = sizeof(sizes) / sizeof(sizes[0]);",
                    "ci.poolSizeCount = sizeof(sizes) / sizeof(sizes[0]) - (xc_dynamic ? 0u : 1u);")
    if name=="nvn_pipeline.cpp":
        # 仅改普通图形 set 0，保留推送、计算、数组及超限布局的原有绑定方式。
        key="    // the pool arrays: the shared layout"
        s=once(s,key,"""    static const bool xc_dynamic=nxrt::config_get_bool("nvn","xc_dynamic_ubo",true);
    if (xc_dynamic && !stages[5] && !pl.push_set0 && !lbs[0].empty() && lbs[0].size()<=64) {
        unsigned count=0;
        bool eligible=true;
        for (const auto& b:lbs[0]) {
            count+=b.descriptorType==VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
            eligible&=b.descriptorCount==1 && (b.descriptorType==VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER ||
                      b.descriptorType==VK_DESCRIPTOR_TYPE_STORAGE_BUFFER);
        }
        if (eligible && count && count<=xc::flow::dynamicLimit &&
            count<=device().properties().limits.maxDescriptorSetUniformBuffersDynamic) {
            pl.xc_dynamic_count=count;
            for (size_t i=0;i<lbs[0].size();++i)
                pl.xc_slot[i]=uint8_t(xc::flow::offsetSlot(lbs[0],lbs[0][i].binding,VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER));
            for (auto& b:lbs[0]) if (b.descriptorType==VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER)
                b.descriptorType=VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
            sig.append("xc_dyn0",7);
        }
    }
""" + key)
        key="                        (lb.descriptorType != VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER &&"
        return '#include "overlap.hpp"\n'+once(s,key,key+"\n                         lb.descriptorType != VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC &&")
    key="VkDescriptorSet build_set(const ProgLayout& pl, uint32_t set, PushSet0* out_push0 = nullptr)"
    s=once(s,key,key[:-1]+", uint32_t* offsets=nullptr)")
    key="            if (use_push0) {\n                const uint32_t pi = out_push0->count++;"
    s=once(s,key,"""            if (set==0 && pl.xc_dynamic_count && d.type==VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER) {
                const uint32_t off=xc::flow::dynamicOffset(bi.offset,bi.range);
                offsets[pl.xc_slot[xc_idx]]=off;
                bi.offset-=off;
                if (!use_tpl) w.descriptorType=VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
                if (rs_on()) ++g_rs.xc_dynamic;
            }
""" + key)
    a=s.index("VkDescriptorSet build_set(")
    b=s.index("    ++g_rs.sets;",a)
    s=s[:a]+once(s[a:b],"for (uint32_t bi_idx : sidx) {", """for (size_t xc_idx=0;xc_idx<sidx.size();++xc_idx) {
        const uint32_t bi_idx=sidx[xc_idx];""")+s[b:]
    key="void bind_sets(const ProgLayout& pl, VkPipelineBindPoint bp) {"
    s=once(s,key,key+"""
    uint32_t offsets[xc::flow::dynamicLimit];
    const uint32_t dyn=pl.xc_dynamic_count;""")
    s=once(s,"ds[set] = build_set(pl, set, set == 0 && pl.push_set0 ? &push0 : nullptr);",
           "ds[set] = build_set(pl, set, set == 0 && pl.push_set0 ? &push0 : nullptr, offsets);")
    # 描述符集相同也可能需要重绑偏移。其他集合仍沿用兼容性和跳过检查。
    s=once(s,"            if (ds[i] && ds[i] != g_bound_ds[i]) {","""            if (ds[i] && (ds[i]!=g_bound_ds[i] || (i==0 && dyn))) {
                if (rs_on() && i==0 && dyn && ds[i]==g_bound_ds[i]) ++g_rs.xc_rebind;""")
    return once(s,"to_bind + i, 0, nullptr);","to_bind + i, i==0 ? dyn : 0, i==0 && dyn ? offsets : nullptr);")

def fast_state(s,once):
    # 验证原有 end_pass 入口已清理绑定。额外查询边界由 query_edges 强制重设。
    before="""    invalidate_bound_state();
    g_dirty = kAllDirty;
    g_vb_dirty_mask = 0xFFFF;
    split_maybe();"""
    if s.count(before)!=1 or s.count("    split_maybe();")!=1:
        raise ValueError("分段入口变化")
    key="    invalidate_bound_state();\n    g_dirty = kAllDirty;      // a fresh command buffer"
    s=once(s,key,"    if (!xc_fast_state()) invalidate_bound_state();\n    g_dirty = kAllDirty;      // a fresh command buffer")
    key="void split_maybe() {"
    s=once(s,key,"""inline bool xc_fast_state() {
    static const bool fast=nxrt::config_get_bool("nvn","xc_fast_state",true);
    return fast;
}
""" + key)
    # 着色器阶段完全相同且世代未变时，省去再次散列。未命中仍走原有 1024 项缓存。
    key="        uint64_t h = reinterpret_cast<uintptr_t>(stages[0])"
    s=once(s,key,"""        static PlSlot* recent=nullptr;
        if (xc_fast_state() && recent && recent->gen==gen && recent->pl &&
            std::memcmp(stages,recent->s,sizeof stages)==0) {
            g_pl=recent->pl;
            if (rs_on()) ++g_rs.xc_program;
        } else {
""" + key)
    key="            ++g_rs.layouts;\n        }"
    s=once(s,key,key+"""
        recent=&sl;
        }""")
    # 只缓存纯格式转换。流号、偏移、步长、实例频率仍取当前绘制的值。
    key="                f = vertex_format(a->format);"
    s=once(s,key,"""                if (xc_fast_state() && unsigned(a->format)<256) {
                    static VkFormat formats[256]{};
                    auto& cached=formats[a->format];
                    if (cached==VK_FORMAT_UNDEFINED) cached=vertex_format(a->format);
                    else if (rs_on()) ++g_rs.xc_format;
                    f=cached;
                } else f=vertex_format(a->format);""")
    s=once(s,"struct RStats {","struct RStats {\n    uint64_t xc_program{},xc_format{},xc_dynamic{},xc_rebind{};")
    key='    NXLOG_I("xc2.replay",'
    return once(s,key,"""    NXLOG_I("xc2.fast","program=%.1f format=%.1f dynamic=%.1f rebind=%.1f",
        s.xc_program/frames,s.xc_format/frames,s.xc_dynamic/frames,s.xc_rebind/frames);
"""+key)

def stats(s,once):
    # 两条描述符路径共用分类。只在抽样帧失配时解析模板，不影响未开启统计的热路径。
    a=s.index("    if (rs_on()) {   // replay_stats: what differs")
    b=s.index("    RsScope rs_alloc(kRsAlloc);",a)
    body=s[s.index("        struct D ",a):s.rindex("    }",a,b)]
    s=s[:a]+"    if (rs_on()) classify();\n"+s[b:]
    body=once(body,"        for (const VkWriteDescriptorSet& w : writes) {","""        if (use_tpl) {
            for (size_t i=0;i<tpl_idx;++i) {
                const auto& desc=pl.bindings[sidx[i]];
                D d{desc.binding,uint32_t(desc.type),0,0,0};
                if (desc.type==VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER || desc.type==VK_DESCRIPTOR_TYPE_STORAGE_BUFFER) {
                    const auto& v=tpl_slots[i].buf;
                    d.a=reinterpret_cast<uint64_t>(v.buffer); d.b=v.offset; d.c=v.range;
                } else {
                    const auto& v=tpl_slots[i].img;
                    d.a=reinterpret_cast<uint64_t>(v.imageView); d.b=reinterpret_cast<uint64_t>(v.sampler); d.c=v.imageLayout;
                }
                cur.push_back(d);
            }
        } else for (const VkWriteDescriptorSet& w : *p_writes) {""")
    body=once(body,"(x.a == y.a ? ofs : buf)", "(x.a == y.a && x.c == y.c ? ofs : buf)")
    body=once(body,"if (x.type == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER)",
              "if (x.type == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER || x.type == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC)")
    key="    if (use_tpl) {\n        if (const VkDescriptorSet hit = g_set_cache.find(key)) { ++g_rs.set_hits; return hit; }"
    s=once(s,key,"    auto classify = [&] {\n"+body+"    };\n"+key+"\n        if (rs_on()) classify();")
    # 同一 present 可包含多次队列提交。抽样分母按不同的 present 计数。
    s=once(s,"    if (was_active) ++g_rs_sampled_frames;","""    static uint64_t previous=UINT64_MAX,g_rs_last_sample=UINT64_MAX;
    if (was_active && previous!=UINT64_MAX && previous!=g_rs_last_sample) {
        ++g_rs_sampled_frames;
        g_rs_last_sample=previous;
    }
    previous=p;""")
    s=once(s,"    if (p < last_p + static_cast<uint64_t>(every)) return;",
           "    if (!g_rs_sampled_frames || p < last_p + static_cast<uint64_t>(every)) return;")
    for key in ("first","uboofs","ubo","tex","other"):
        s=once(s,"s.miss_"+key+" * pf","s.miss_"+key+" / frames")
    # prep 三段使用同一时钟的连续标记，计入父项一次。分段时间是嵌套计时。
    s=once(s,"kRsPrepUpscale,   //","kRsPrepUpscale, kRsSplit,   //")
    s=once(s,"    const RStats& s = g_rs;","""    g_rs.cyc[kRsPrep]+=g_rs.cyc[kRsPrepAttach]+g_rs.cyc[kRsPrepTex]+g_rs.cyc[kRsPrepUpscale];
    const RStats& s = g_rs;""")
    s=once(s,"    if (!split_flush(*F)) return;","    RsScope rs_split(kRsSplit);\n    if (!split_flush(*F)) return;")
    key='    NXLOG_I("nvn.rstats", "%.0f frames:'
    return once(s,key,"""    NXLOG_I("xc2.replay","samples=%.0f total=%.3f head=%.3f prep=%.3f fb=%.3f pass=%.3f pipe=%.3f dyn=%.3f sets=%.3f vb=%.3f call=%.3f out=%.3f dispatch=%.3f alloc=%.3f split=%.3f first=%.1f ofs=%.1f buf=%.1f tex=%.1f other=%.1f",
        frames,fms(kRsAll),fms(kRsHead),fms(kRsPrep),fms(kRsFb),fms(kRsPass),fms(kRsPipe),fms(kRsDyn),
        fms(kRsSets),fms(kRsVb),fms(kRsCall),fms(kRsOut),fms(kRsDispatch),fms(kRsAlloc),fms(kRsSplit),
        s.miss_first/frames,s.miss_uboofs/frames,s.miss_ubo/frames,s.miss_tex/frames,s.miss_other/frames);
""" + key)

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
