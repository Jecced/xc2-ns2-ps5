# SPDX-License-Identifier: GPL-3.0-or-later
"""缩小每个提交槽的固定开销。溢出块沿用上游按 GPU 完成序号回收的路径。"""


def slots(s, once):
    s = '#include "submission_memory.hpp"\n' + s
    ring = s[s.index('constexpr uint32_t kSlots ='):s.index('constexpr uint32_t kGpMax =')]
    if not ring.startswith('constexpr uint32_t kSlots = 72;') or len(ring) > 720:
        raise ValueError("上游提交槽布局变化")
    s = once(s, ring, 'constexpr uint32_t kSlots = xc::ps5::UploadMemory::slots;\n')
    old = s[s.index('constexpr VkDeviceSize kUploadBytes ='):s.index('// Live-count gauges')]
    if '16ull << 20' not in old or len(old) > 500:
        raise ValueError("上游上传缓冲布局变化")
    s = once(s, old, '''using XcUpload=xc::ps5::UploadMemory;
constexpr VkDeviceSize kUploadBytes=XcUpload::chunk;

''')
    s = once(s, 'd.create_buffer(kUploadBytes, usage, gfx::MemoryUse::Upload, &s.upload,',
             'd.create_buffer(XcUpload::base, usage, gfx::MemoryUse::Upload, &s.upload,')
    s = once(s, 'if (off + size <= kUploadBytes)', 'if (XcUpload::fits(off,size))')
    s = once(s, '    VkDeviceSize overflow_off = 0;',
             '    VkDeviceSize overflow_off = 0;\n    xc::ps5::UploadAttempt xc_upload;')
    s = once(s, '    s.upload_off = 0;', '    s.upload_off = 0;\n    s.xc_upload={};')
    s = once(s, 'if (o2 + size <= cur.size)', 'if (o2<=cur.size && size<=cur.size-o2)')
    s = once(s, '        gfx::Buffer chunk;\n        if (g->upload_pool.empty()) retire();',
             '''        gfx::Buffer chunk{};
        if (g->upload_pool.empty() && size>s.xc_upload.ceiling) return {};
        if (g->upload_pool.empty()) retire();''')
    s = once(s, '''            if (g->dev->create_buffer(kUploadBytes, usage, gfx::MemoryUse::Upload, &chunk, "nvn upload chunk") != VK_SUCCESS) {
                NXLOG_E(kTag, "upload chunk of %llu bytes failed", static_cast<unsigned long long>(kUploadBytes));''',
             '''            using Outcome=xc::ps5::UploadAttempt::Result;
            if (!s.xc_upload.acquire(size,[&](uint64_t bytes) {
                chunk={};
                auto rc=g->dev->create_buffer(bytes, usage, gfx::MemoryUse::Upload, &chunk, "nvn upload chunk");
                if (rc==VK_SUCCESS) return Outcome::ready;
                return rc==VK_ERROR_OUT_OF_DEVICE_MEMORY || rc==VK_ERROR_OUT_OF_HOST_MEMORY ?
                    Outcome::exhausted : Outcome::fatal;
            })) {
                static unsigned misses=0;
                if (++misses<=3 || misses%256==0)
                    NXLOG_E(kTag, "upload unavailable bytes=%llu count=%u", static_cast<unsigned long long>(size),misses);''')
    s = once(s, 'if (!lost && g->upload_pool.size() < kUploadPoolMax)',
             'if (!lost && b.size==kUploadBytes && g->upload_pool.size() < kUploadPoolMax)')
    s = once(s, 'if (g->upload_pool.size() < kUploadPoolMax)',
             'if (b.size==kUploadBytes && g->upload_pool.size() < kUploadPoolMax)')
    # 只有空闲列表持有的块受此上限约束。未完成的提交和独占的大块不截断。
    old = 'constexpr size_t kUploadPoolMax = 8;'
    if s.count(old) != 2:
        raise ValueError("上游上传回收入口变化")
    s = s.replace(old, 'constexpr size_t kUploadPoolMax = XcUpload::idle;')
    s = once(s, '    // Pooled 16 MiB overflow chunk arena: avoids calling vkCreateBuffer/vkAllocateMemory per allocation when >16 MiB/submission!',
             '    // 超过常驻区时先复用已完成的溢出块，超过单块容量仍走专用上传。')
    s = once(s, 'before allocating a new 16 MiB chunk', 'before allocating a new chunk')
    s = once(s, 'reusable 16 MiB chunks borrowed', 'reusable overflow chunks borrowed')
    s = once(s, '    return staging(size + align);', '''    if (size>UINT64_MAX-align) return {};
    return staging(size + align);''')
    # 第一个描述符池按原来一半分配。若单个布局过大或一帧绘制很多，原重试路径
    # 会在同一槽继续申请完整规格的池，禁止减少一次分配可容纳的最大布局。
    s = once(s, 'VkDescriptorPool new_dpool() {\n    const VkDescriptorPoolSize sizes[] = {',
             'VkDescriptorPool new_dpool(bool first) {\n    VkDescriptorPoolSize sizes[] = {')
    s = once(s, '    ci.maxSets = 1u << 14;', '''    ci.maxSets = first ? XcUpload::sets : 1u << 14;
    if(first) for(auto& size:sizes) size.descriptorCount/=2;''')
    s = once(s, 'VkDescriptorPool p = new_dpool();', 'VkDescriptorPool p = new_dpool(s.dpools.empty());')
    return once(s, '    for (Slot& s : gp->slots)\n        if (!create_slot(s)) {', '''    gp->upload_pool.reserve(XcUpload::idle);
    NXLOG_I(kTag,"upload budget slots=%u fixed_mib=%u chunk_mib=%u idle_max_mib=%u first_sets=%u",
        kSlots,unsigned(kSlots*XcUpload::base>>20),unsigned(kUploadBytes>>20),
        unsigned(kUploadBytes*XcUpload::idle>>20),XcUpload::sets);
    for (Slot& s : gp->slots)
        if (!create_slot(s)) {''')


def commands(s, once, section):
    s = '#include "command_cache.hpp"\n' + s
    return section(s, '// Pooled uninitialized byte buffer for CmdList', '// Charges one record', '''
void be::CmdBytes::reserve(size_t need) {
    if(need<=cap) return;
    if(xc::ps5::commands().grow(ptr,cap,len,need,[](uint8_t* old,size_t bytes) {
        return static_cast<uint8_t*>(std::realloc(old,bytes));
    })) return;
    // 记录接口要求返回完整的可写区。回收、最小扩容和应急块均失败时不可越界写旧区。
    NXLOG_E("xc2.memory","command storage exhausted after recovery need=%zu previous=%zu",need,cap);
    std::abort();
}

void be::CmdBytes::release() {
    if(!ptr) return;
    if(!xc::ps5::commands().keep({ptr,cap})) std::free(ptr);
    ptr=nullptr;
    len=cap=0;
}

''')


def command_header(s, once):
    # 传入实际需求，正常扩容仍翻倍，内存紧张时才按最小容量重试。
    return once(s, '        if (need > cap) reserve(need > cap * 2 ? need : (cap ? cap * 2 : size_t(32768)));',
                '''        if(need<at) std::abort();
        if(need>cap) reserve(need);''')


def device(s, once):
    s = '#include "memory_relief.hpp"\n#include "dynamic_resolution.hpp"\n#include "resize_targets.hpp"\n' + s
    # 同尺寸族的附件一起复用、一起回收。常驻素材和小缓冲不占据已释放的大块。
    s = once(s, 'VmaPool create_stream_tex_pool(VmaAllocator vma, uint32_t* memory_type) {',
             'VmaPool create_stream_tex_pool(VmaAllocator vma, uint32_t* memory_type, VkDeviceSize block=kStreamTextureBlock) {')
    s = once(s, '    pci.blockSize = kStreamTextureBlock;', '    pci.blockSize = block;')
    anchor = '        stream_tex_pool_ = create_stream_tex_pool(vma_, &tex_type);'
    s = once(s,anchor,anchor+'\n        resize_pool_ = create_stream_tex_pool(vma_, nullptr, xc::ps5::ResizeRoom::block);')
    anchor = '    if (vma_ && stream_tex_pool_) {'
    s = once(s,anchor,'''    if (vma_ && resize_pool_) {
        vmaDestroyPool(vma_, resize_pool_);
        resize_pool_=nullptr;
    }
''' + anchor)
    anchor = '    if (stream_tex_pool_ && is_stream_texture(ci)) ai.pool = stream_tex_pool_;'
    s = once(s,anchor,anchor+'''
    else if (resize_pool_ && ci.imageType==VK_IMAGE_TYPE_2D && ci.tiling==VK_IMAGE_TILING_OPTIMAL &&
             ci.samples==VK_SAMPLE_COUNT_1_BIT && ci.arrayLayers==1 &&
             !(ci.flags & (VK_IMAGE_CREATE_SPARSE_BINDING_BIT | VK_IMAGE_CREATE_DISJOINT_BIT)) &&
             (ci.usage & (VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT |
                          VK_IMAGE_USAGE_STORAGE_BIT)) &&
             (xc::ps5::scene_target(ci.extent.width,ci.extent.height,true) ||
              xc::ps5::step_targets(ci.extent.width,ci.extent.height)))
        ai.pool=resize_pool_;''')
    s = once(s, 'if (r != VK_SUCCESS && ai.pool) {',
             'if (r != VK_SUCCESS && r != VK_ERROR_DEVICE_LOST && ai.pool) {')
    # 先保留专用纹理池到默认池的既有回退。只在内存不足时再试，不重试设备丢失。
    for kind,call,anchor in [
        ("Image", "vmaCreateImage(vma_, &ci, &ai, &handle, &alloc, nullptr)",
         '    if (r != VK_SUCCESS) {\n        if (why) *why = "vmaCreateImage failed'),
        ("Buffer", "vmaCreateBuffer(vma_, &bi, &ai, &b.buffer, &b.allocation, &info)",
         '    if (r != VK_SUCCESS) return r;\n    vk_gauge_buffers().add(1);'),
    ]:
        reset = 'handle=VK_NULL_HANDLE; alloc=nullptr;' if kind == "Image" else 'b={}; info={};'
        s = once(s, anchor, '''    if(r==VK_ERROR_OUT_OF_DEVICE_MEMORY || r==VK_ERROR_OUT_OF_HOST_MEMORY) {
        xc::ps5::relief.signal();
        ''' + reset + '''
        r=''' + call + ''';
        if(r==VK_SUCCESS) ++xc::ps5::relief.gpuHits;
        ''' + ('else if(r==VK_ERROR_OUT_OF_DEVICE_MEMORY || r==VK_ERROR_OUT_OF_HOST_MEMORY) xc::ps5::dynamic_resolution.allocation_failed();' if kind=="Image" else '') + '''
    }
''' + anchor)
    return s


def resize_texture(s, once):
    s = '#include <vk_mem_alloc.h>\n' + s
    s = once(s, 'struct TexGpu {', '''struct TexGpu {
    bool xc_image_oom=false;
    unsigned xc_levels=0, xc_last_use=0;''')
    # 只给候选尺寸的 GPU 纹理记使用帧。别名共享时间戳，采样和写入都更新。
    anchor = '    if (t->gpu) return t->gpu->failed ? nullptr : t->gpu;'
    s = once(s, anchor, '''    if (auto* image=t->gpu) {
        if (image->xc_levels) image->xc_last_use=unsigned(counters().presents.load(std::memory_order_relaxed));
        return image->failed ? nullptr : image;
    }''')
    s = once(s, '            t->gpu = ag;', '''            t->gpu = ag;
            if (ag->xc_levels) ag->xc_last_use=unsigned(counters().presents.load(std::memory_order_relaxed));''')
    s = once(s, '    g->img = ni;\n    g->base = s.base;', '''    g->img = ni;
    g->base = s.base;
    g->xc_levels=xc::ps5::step_targets(g->base.width,g->base.height);
    g->xc_last_use=unsigned(counters().presents.load(std::memory_order_relaxed));''')
    call = 'device().create_image(make_desc(is, chosen, usage, flags), &g->img, &why2)'
    s = once(s, '    if (' + call + ' != VK_SUCCESS) {', '''    g->xc_levels=xc::ps5::step_targets(g->base.width,g->base.height);
    g->xc_last_use=unsigned(counters().presents.load(std::memory_order_relaxed));
    const VkResult image_result=''' + call + ''';
    if (image_result!=VK_SUCCESS) {
        g->xc_image_oom=image_result==VK_ERROR_OUT_OF_DEVICE_MEMORY || image_result==VK_ERROR_OUT_OF_HOST_MEMORY;''')
    anchor = 'void tex_mark_gpu_written(Texture* t) {'
    return once(s, anchor, '''#include "resize_targets.inc"

// 纹理解平铺会按历史最大尺寸保留工作缓冲。切档前只收回已完成的槽位。
// 复用时原路径重新分配工作缓冲并更新描述符，保留描述符集本身。
extern "C" void xc_release_untile_scratch() {
    const auto done=completed_serial();
    uint64_t bytes=0;
    for (auto& e:g_untile.ring) {
        if (!e.scratch || e.serial>done) continue;
        bytes+=e.scratch.size;
        device().destroy_buffer(e.scratch);
        e.scratch={};
        e.serial=0;
    }
    if (bytes) NXLOG_I("xc2.resize","untile_mib=%llu",(unsigned long long)(bytes>>20));
}
''' + anchor)


def physical(s, once):
    call = 'sceKernelAllocateDirectMemory(0, dend, kVammUnit, kVammUnit, PS5_KERNEL_DIRECT_TYPE_CPU, &phys)'
    return '#include "memory_relief.hpp"\n' + once(s, 'if ('+call+' != 0) {',
        '''auto& relief=xc::ps5::relief;
        if(relief.retry([&]{return '''+call+''';},[](int rc){return rc!=0;},relief.pageHits)!=0) {''')


def pressure(s, once):
    s = '#include "resize_targets.hpp"\n' + s
    s = '#include "nxrt/config.h"\n#include "resolution.hpp"\n#include "temporal.hpp"\n#include "scene.hpp"\n' + s
    s = once(s, '                static unsigned misses=0;\n                if (++misses<=3 || misses%256==0)',
        '''                if (!g->dev->device_lost()) xc::ps5::dynamic_resolution.allocation_failed();
                static unsigned misses=0;
                if (++misses<=3 || misses%256==0)''')
    s = once(s, 'void submit_recorded() {', '''extern "C" void xc_drop_resize_images();
extern "C" void xc_retire_scene_targets(bool);
extern "C" void xc_retire_dynamic_targets(unsigned);
extern "C" void xc_release_untile_scratch();
extern "C" void xc_fsr_retry();

// 预检结束时，游戏线程可能还在提交旧尺寸帧。等它消费目标高度后再排入队列，
// 让旧帧完整执行，且在首个新尺寸提交之前释放附件和历史图像。
extern "C" void xc_queue_resize(bool native) {
    if (!g) return;
    {
        std::lock_guard<std::mutex> lk(g->qmu);
        if (g->stop) return;
        g->queue.push_back([native] {
            if (g->recording || g->dev->device_lost()) return;
            flush_batch();
            {
                std::lock_guard<std::mutex> lock(g->dev->queue_mutex());
                if (vkDeviceWaitIdle(g->dev->device())!=VK_SUCCESS || read_completed()<g->flushed ||
                    g->dev->device_lost()) return;
                xc_drop_resize_images();
                // 原生 4K 无需再做空间放大。只归还中间图，下次缩放仍沿用管线。
                if (native && g->output_ok) g->output.release_spatial_idle();
            }
            retire();
            xc_retire_scene_targets(!native);
            xc_fsr_retry();
            xc::ps5::scene_cut();
        });
        g_gauge_render_queue.add(1);
    }
    g->qcv.notify_one();
}

// present_batch_done 已归还合批的命令。拒绝切档时不销毁正在使用的超分上下文。
extern "C" void xc_finish_resize() {
    auto& sizes=xc::ps5::dynamic_resolution;
    if (!g || !on_render_thread() || g->dev->device_lost()) return;
    if (sizes.after_present && !g->recording && g->batch.empty()) {
        if (const auto old=sizes.history.take()) xc_retire_dynamic_targets(old);
    }
    sizes.finish_menu(xc::ps5::temporal_mode.load()==2,[]()->uint64_t {
        if (g->recording || !g->batch.empty()) return 0;
        {
            std::lock_guard<std::mutex> lock(g->dev->queue_mutex());
            if (vkDeviceWaitIdle(g->dev->device())!=VK_SUCCESS || read_completed()<g->flushed ||
                g->dev->device_lost()) return 0;
        }
        retire();
        for (auto& b:g->upload_pool) g->dev->destroy_buffer(b);
        g->upload_pool.clear();
        xc_release_untile_scratch();
        const auto room=xc::ps5::ResizeRoom::read(sceKernelGetDirectMemorySize(),
            xc::ps5::DynamicResolution::required_4k(xc::ps5::temporal_mode.load()==2),
            [](int64_t lo,int64_t hi,int64_t& start,size_t& bytes) {
                return sceKernelAvailableDirectMemorySize(lo,hi,65536,&start,&bytes)==0;
            });
        NXLOG_I("xc2.resize","preflight largest_mib=%llu usable_mib=%llu",
                (unsigned long long)(room.largest>>20),(unsigned long long)(room.usable>>20));
        return room.usable;
    },[](int index) {
        const bool ok=xc::ps5::write_resolution(index);
        NXLOG_W("xc2.memory","native 4K fallback index=%d persisted=%d",index,int(ok));
        return ok;
    });
}

void submit_recorded() {''')
    s = '#include "command_cache.hpp"\n#include "movie_budget.hpp"\n' + s
    old = 'constexpr size_t kUploadPoolMax = XcUpload::idle;'
    if s.count(old)!=2:
        raise ValueError("上游回收入口数量变化")
    s=s.replace(old, 'const size_t kUploadPoolMax=xc::ps5::relief.conserve()?0:XcUpload::idle;')
    s=once(s,'    Slot slots[kSlots];','''    Slot slots[kSlots];
    xc::ps5::Watermarks water;
    unsigned pollClock=0;
    uint64_t available=UINT64_MAX;
    bool armed=false;''')
    s=once(s,'Slot& acquire_slot() {','''// 只从渲染线程的提交边界回收。工作线程和来宾映射线程只发送请求。
static void check_memory() {
    auto& r=xc::ps5::relief;
    const bool forced=r.requested.exchange(false);
    if((g->pollClock++%8)!=0 && !forced) return;
    const auto range=xc::ps5::movie_available();
    g->available=range;
    const bool changed=g->water.update(range,forced);
    r.tight.store(g->water.lowMemory);
    if(!g->armed && range>=(640ull<<20) && !r.events.load()) {
        g->armed=true;
        r.spare.arm();
        xc::ps5::commands().prepare();
        NXLOG_I("xc2.memory","reserves direct=%d command=%d",r.spare.offset.load()>=0,
                xc::ps5::commands().rescue.load()!=nullptr);
    }
    if(!changed && !forced) return;
    size_t released=0,commands=0;
    if(g->water.lowMemory) {
        for(auto& b:g->upload_pool) {released+=b.size;g->dev->destroy_buffer(b);}
        g->upload_pool.clear();
        commands=xc::ps5::commands().drain();
        r.trimCpu();
    }
    NXLOG_I("xc2.memory","pressure=%u range_mib=%llu idle_upload_mib=%zu idle_cmd_kib=%zu events=%u spare_released=%u page_retry=%u gpu_retry=%u command_retry=%u rescue=%u",
        unsigned(g->water.lowMemory),(unsigned long long)(range>>20),released>>20,commands>>10,
        r.events.load(),r.returned.load(),r.pageHits.load(),r.gpuHits.load(),r.cmdHits.load(),r.rescued.load());
}

Slot& acquire_slot() {''')
    s=once(s,'    retire(1500000);   // 1.5 ms per-frame teardown budget: spreads scene-switch resource frees smoothly across frames',
        '''    check_memory();
    retire(!g->water.lowMemory?1500000:g->available>=(96ull<<20)?4000000:0);''')
    s=once(s,'    for (VkDescriptorPool p : s.dpools) vkResetDescriptorPool(g->dev->device(), p, 0);',
        '''    // 该槽的时间线已完成，回收低余量时不再使用的扩展池。
    if(g->water.lowMemory) while(s.dpools.size()>1) {
        vkDestroyDescriptorPool(g->dev->device(),s.dpools.back(),nullptr);
        vk_gauge_descriptor_pools().sub(1);
        s.dpools.pop_back();
    }
    for (VkDescriptorPool p : s.dpools) vkResetDescriptorPool(g->dev->device(), p, 0);''')
    return once(s,'    vkDeviceWaitIdle(d.device());','''    vkDeviceWaitIdle(d.device());
    xc::ps5::relief.spare.release();
    xc::ps5::commands().shutdown();''')
