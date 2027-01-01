# SPDX-License-Identifier: GPL-3.0-or-later
"""可选的动态缓冲区提前复用。只改变获取双缓冲槽时的内部等待。"""


def apply(name, s, once):
    if name=='nvn_gpu_internal.h':
        return once(s,'struct Frame {','''struct Frame {
    VkEvent xc_marker=VK_NULL_HANDLE;
    bool xc_ready=false,xc_early=false;''')
    if name=='api_device.cpp':
        s=once(s,'void xc_join_present();','void xc_join_present(); bool xc_wait_dynamic(uint64_t);')
        key=' be::gpu::wait_serial(slot_serial, UINT64_MAX);'
        return once(s,key,''' {
        if (!sync || !be::host_of<be::Sync>(sync) || !nvn2_sync_scope() ||
            !be::gpu::xc_wait_dynamic(slot_serial)) be::gpu::wait_serial(slot_serial, UINT64_MAX);
    }''')
    if name=='nvn_gpu.cpp':
        def after(key,add):
            nonlocal s
            s=once(s,key,key+add)
        after('    VkSemaphore timeline = VK_NULL_HANDLE;', '''
    // 每个事件的重置仍受该提交槽的原始围栏保护。锁避免查询和重置并发。
    struct Dynamic {
        std::mutex lock;
        VkEvent marker=VK_NULL_HANDLE;
        uint64_t ready=0;
    } xc_dynamic[kSlots];''')
        after('    if (gp->present_timeline) { vkDestroySemaphore(d.device(), gp->present_timeline, nullptr); vk_gauge_semaphores().sub(1); }','''
    for(auto& m:gp->xc_dynamic) if(m.marker) vkDestroyEvent(d.device(),m.marker,nullptr);''')
        after('    policy={interval,narrow,false,0,maxParts,first};','''
    static const auto dynamic=nxrt::config_get_int("nvn","xc_dynamic_tail",0);
    if ((dynamic==1 || dynamic==2) && !unsignalled && s.xc_frame.extent==((uint64_t(2560)<<32)|1440) && maxParts==2 &&
        first==2900 && interval==550 && !xc::ps5::in_event.load() && !xc::ps5::ui_paused.load() &&
        vkCreateEvent && vkResetEvent && vkDestroyEvent && vkCmdSetEvent && vkGetEventStatus) {
        auto& m=g->xc_dynamic[&s-g->slots];
        std::lock_guard<std::mutex> lk(m.lock);
        m.ready=0;
        VkEventCreateInfo ci={VK_STRUCTURE_TYPE_EVENT_CREATE_INFO};
        if(!m.marker && vkCreateEvent(g->dev->device(),&ci,nullptr,&m.marker)!=VK_SUCCESS)
            m.marker=VK_NULL_HANDLE;
        if(m.marker && vkResetEvent(g->dev->device(),m.marker)==VK_SUCCESS)
            f.xc_marker=m.marker;
        f.xc_early=f.xc_marker && dynamic==2;
    }''')
        after('    s.pro_final = end_prologue(s);\n    if (!unsignalled) {','''
        // 只有全部尾段录制结束并检查通过，游戏线程才能看到信号。
        if (!aborted && f.xc_ready) {
            auto& m=g->xc_dynamic[&s-g->slots];
            std::lock_guard<std::mutex> lk(m.lock);
            m.ready=serial;
        }''')
        key='bool wait_serial(uint64_t serial, uint64_t timeout_ns) {'
        return once(s,key,'''bool xc_wait_dynamic(uint64_t serial) {
    static const auto enabled=nxrt::config_get_int("nvn","xc_dynamic_tail",0);
    if ((enabled!=1 && enabled!=2) || !g || !serial || g->dev->device_lost() || presents_since(serial)!=2) return false;
    if (serial_done(serial)) return true;
    for(auto& m:g->xc_dynamic) {
        std::unique_lock<std::mutex> lk(m.lock);
        if(m.ready!=serial) continue;
        nxrt::HitchTimer ht(nxrt::kHpGameSyncWait);
        const auto t=xc::flow::now();
        for (;;) {
            const auto status=vkGetEventStatus(g->dev->device(),m.marker);
            if(status==VK_EVENT_SET) break;
            if(status!=VK_EVENT_RESET || xc::flow::now()-t>=8000) return false;
            if(serial_done(serial)) return true;
            std::this_thread::sleep_for(std::chrono::microseconds(60));
        }
        lk.unlock();
        static thread_local uint64_t n=0,saved=0,us=0;
        us+=xc::flow::now()-t;
        // 事件只允许游戏改写动态数据，绝不能用它推进整帧的完成序号。
        saved+=read_completed()<serial;
        if(++n==120) {
            NXLOG_I("xc2.p0wait","serial=%llu n=120 early=%u mean_us=%u",(unsigned long long)serial,unsigned(saved),unsigned(us/n));
            n=saved=us=0;
        }
        return true;
    }
    return false;
}

'''+key)
    if name!='nvn_replay.cpp':return s
    s='#include "ring_ranges.hpp"\n'+s
    key='void gpu_wrote(uint64_t addr, uint64_t size, int use) {'
    s=once(s,key,'''xc::ps5::RingRanges<1024> pending,reads_seen;
struct Snapshot {
    // 失败位分别覆盖范围、预算、在途写、地址、分配、非时间戳写、影子缓冲、
    // 存储缓冲、实例快照、纹素缓冲、未支持的命令和分层复制。
    unsigned mask=0,reads=0,writes=0,ssbos=0;
    uint64_t bytes=0,big=0;
    bool tail=false;
    unsigned point=0,unknown=0,report=0,nreports=0;
    uint64_t target=0;
    void begin() {
        tail=true;
        reads_seen.clear();
        pending.clear();
        const auto done=poll_completed();
        if (g_gw_lost_serial>done) mask|=4;
        for(size_t i=0;i<g_gw_count;++i) {
            const auto& w=g_gw[i];
            if(w.serial>done && !pending.add(w.lo,w.hi-w.lo)) mask|=4;
        }
    }
    bool settled(uint64_t addr,uint64_t size) {
        return pending.disjoint(addr,size) && reads_seen.add(addr,size);
    }
    void copy(BufRef& b,uint64_t addr,uint64_t size,uint64_t align) {
        if(!tail || mask) return;
        if(!size || !b.ok || !addr || !align || b.snapped || size>b.avail || size>UINT64_MAX-addr) {mask|=1;return;}
        if(size>(4u<<20)-bytes) {mask|=2;big=size;return;}
        if(!settled(addr,size)) {mask|=4;return;}
        auto* src=host_ptr(addr);
        if(!src){mask|=8;return;}
        auto u=F->upload(size,align);
        if(!u){mask|=16;return;}
        std::memcpy(u.ptr,src,size);
        b={u.buffer,u.offset,size,true,true};++reads;bytes+=size;
    }
};
Snapshot snap;
''' + key+'''
    if(snap.tail) {
        if(use==kWriteUpdate && size==16 && addr==snap.target && snap.nreports==1 &&
            reads_seen.disjoint(addr,size) && pending.add(addr,size)) ++snap.writes;
        else snap.mask|=32;
    }''')
    key='void run_list(const CmdList& list, int depth) {'
    s=once(s,key,'''void xc_mark_tail() {
    if(F->xc_marker && !snap.tail && !P.open &&
        !g_xfb_active && !g_trace && !g_dbg_depth && !g_xc_scene_copy.pending && !mirror_capture_on()) {
        flush_pending_reports();
        vkCmdSetEvent(F->cb,F->xc_marker,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT);
        snap.begin();
        snap.point=xc::flow::current ? xc::flow::current->draws : 0;
        if(out_any() || g_xfb_active || mirror_capture_on())snap.mask|=64;
        // 强制重建绑定，防止沿用指向原池的描述符或顶点地址。
        invalidate_bound_state();
        g_set_cache.clear();
        g_sets_cb=VK_NULL_HANDLE;
        g_pushed0.cb=VK_NULL_HANDLE;
        g_vb_bound_in_cb=false;
        g_dirty=kAllDirty;
        g_vb_dirty_mask=0xFFFF;
    }
}

''' + key)
    key='                dlss_replay(*F, r.payload<P_EvaluateDlss>().eval);'
    s=once(s,key,'                xc_mark_tail();\n'+key)
    key='                            bi = {br.buffer, br.offset, std::min<VkDeviceSize>({want, br.avail, 65536})};'
    s=once(s,key,'''                            snap.copy(br,bind.addr,std::min<VkDeviceSize>(want,br.avail),std::max<VkDeviceSize>(align,256));
''' + key)
    key='                    const GState::Bind& bind = S.ssbo[d.nvn_stage][slot];'
    s=once(s,key,key+'''
                        if(snap.tail){snap.mask|=128;++snap.ssbos;}''')
    key='                vbuf[binding] = br.buffer;'
    s=once(s,key,'''                if(!empty_vb && S.stream[binding].divisor<=0) snap.copy(br,vb.addr,std::min<uint64_t>(vb.size,br.avail),16);
''' + key)
    key='        BufRef br = resolve_read(p.index_address, index_range_bytes(static_cast<int>(p.type), p.count), kReadIndex);'
    s=once(s,key,key+'''
        snap.copy(br,p.index_address,index_range_bytes(static_cast<int>(p.type),p.count),16);''')
    key='    const uint32_t need = g_key_inst_mask & ~g_vb_safe_mask;'
    s=once(s,key,key+'''
    if(snap.tail && need && (!snapshot_instances_on() || !F))snap.mask|=256;''')
    a=s.index('void snapshot_instances(')
    b=s.index('void do_draw_arrays(',a)
    if s[a:b].count('continue;')!=4: raise ValueError("实例快照路径已变化")
    part=s[a:b].replace('continue;', '{if(snap.tail)snap.mask|=256;continue;}')
    key='        UploadAlloc u = F->upload(bytes, 16);'
    part=once(part,key,'''        if(snap.tail && !snap.mask && !snap.settled(vb.addr,bytes))snap.mask|=256;
'''+key)
    s=s[:a]+part+s[b:]
    key='            const bool storage = d.type == VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER;'
    if s.count(key)!=2: raise ValueError("纹素缓冲区绑定位置已变化")
    s=s.replace(key,'            if(snap.tail)snap.mask|=512;\n'+key)
    key='            case Op::SetRenderTargets: {'
    s=once(s,key,key+'''
                // 仅在超分之前的一小段命令中寻找无存储绑定的区间，实际绑定仍须逐一验证。
                if (F->xc_early && !snap.tail && xc::flow::current && xc::flow::current->draws>=3750) {
                    auto look=r;
                    for(unsigned j=0;j<1024 && look.next();++j) {
                        auto next=look.op();
                        if(next==Op::EvaluateDlss) {
                            end_pass();
                            xc_mark_tail();
                            break;
                        }
                        if(next==Op::BindBuffers && look.payload<P_BindBuffers>().kind==kBufStorage) break;
                    }
                }''')
    key='        const Op op = r.op();\n        if (op >= Op::DrawArrays) {'
    s=once(s,key,key+'''
            if(snap.tail) switch(op){
              case Op::DrawArrays: case Op::DrawElements: case Op::DrawTexture:
              case Op::ReportCounter: case Op::ResetCounter: case Op::Barrier:
              case Op::ClearColor: case Op::ClearDepthStencil: case Op::ClearTexture:
              case Op::DiscardColor: case Op::DiscardDepthStencil: case Op::CopyTextureToTexture:
              case Op::EvaluateDlss: case Op::CopyBufferToTexture: case Op::Downsample: case Op::FenceSync: case Op::WaitSync: case Op::CallCommands:
              case Op::PushDebugGroup: case Op::PopDebugGroup: case Op::PushConstants: break;
              default: snap.mask|=1024;snap.unknown=unsigned(op);break;
            }''')
    key='    c.bufferOffset = br.offset;\n    gfx::Buffer tmp;'
    s=once(s,key,'''    if(snap.tail && to_texture) {
        if (c.imageExtent.depth!=1 || c.imageSubresource.layerCount!=1 || stride<row_bytes ||
            c.bufferRowLength<rw || bpb>16 || (16%bpb)) snap.mask|=2048;
        else snap.copy(br,p.address,buf_bytes,16);
    }
'''+key)
    key='            case Op::ReportCounter: {\n                const auto& p = r.payload<P_Counter>();'
    s=once(s,key,key+'''
                if(snap.tail) {
                    ++snap.nreports;
                    snap.target=p.address;
                    snap.report=unsigned(p.type);
                }''')
    key='void replay_begin_submit(Frame& f) {'
    s=once(s,key,key+'\n    snap={};')
    key='    mirror_end_submit();'
    return once(s,key,'''    if (f.xc_marker && f.serial%30==0)NXLOG_I("xc2.p0","serial=%llu cut=%u mask=%u copies=%u bytes=%llu big=%llu ssbos=%u reports=%u op=%u kind=%u nr=%u point=%u",
        (unsigned long long)f.serial,unsigned(snap.tail),snap.mask,snap.reads,(unsigned long long)snap.bytes,(unsigned long long)snap.big,snap.ssbos,snap.writes,snap.unknown,snap.report,snap.nreports,snap.point);
    // 允许独立的时间戳输出，原来的 NVN 同步对象仍绑定完整提交。
    f.xc_ready=f.xc_marker && snap.tail && !snap.mask && snap.reads && !out_any() &&
        snap.writes==snap.nreports && (!snap.writes || snap.report==NVN_COUNTER_TYPE_TIMESTAMP ||
        snap.report==NVN_COUNTER_TYPE_TIMESTAMP_TOP);
    snap.tail=false;
''' + key)
