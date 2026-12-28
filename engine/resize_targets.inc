// SPDX-License-Identifier: GPL-3.0-or-later
// 在 NVN 渲染线程的切档边界执行。只销毁显存副本，保留游戏的纹理对象和内存池。
// 同一目标可能有多个采样/附件别名，必须完整持有整组才能解除描述符绑定。
static void xc_retire_targets(bool native,unsigned levels) {
    struct Selection { bool native; unsigned old,now; };
    Selection request{native,levels,unsigned(counters().presents.load(std::memory_order_relaxed))};
    auto objects=texture_registry_collect([](const Texture& t,void* arg) {
        const auto* g=t.gpu;
        const auto& q=*static_cast<const Selection*>(arg);
        if (!g || t.is_display || t.vpool || g->sparse || g->cube || g->transcoded ||
            g->layers!=1 || g->type!=VK_IMAGE_TYPE_2D || g->base.depth!=1) return false;
        if (q.old) {
            if (!(q.old & g->xc_levels) || q.now-g->xc_last_use<xc::ps5::ResizeHistory::grace-2) return false;
        } else if (!xc::ps5::scene_target(g->base.width,g->base.height,q.native) &&
                   (q.native || !g->xc_levels)) return false;
        if (g->failed) return g->xc_image_oom;
        constexpr auto targets=VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT |
            VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_STORAGE_BIT;
        return g->gpu_written && g->img.allocation && (g->usage & targets)!=0;
    },&request);
    std::sort(objects.begin(),objects.end(),[](const auto& a,const auto& b) {
        return std::less<TexGpu*>{}(a->gpu,b->gpu);
    });
    uint64_t bytes=0;
    unsigned images=0,aliases=0,misses=0;
    for (size_t i=0,end=0;i<objects.size();i=end) {
        auto* gpu=objects[i]->gpu;
        bool safe=true;
        do {
            const auto* t=objects[end++].get();
            if (t->destroyed.load() || (!gpu->failed && t->cpu_dirty.load())) safe=false;
        } while (end<objects.size() && objects[end]->gpu==gpu);
        if (!safe || int(end-i)!=gpu->refs) continue;
        if (gpu->failed) ++misses;
        else {
            VmaAllocationInfo info{};
            vmaGetAllocationInfo(device().allocator(),gpu->img.allocation,&info);
            bytes+=info.size;
            ++images;
        }
        for (auto j=i;j<end;++j) {
            auto* t=objects[j].get();
            t->gpu=nullptr;
            pool_texture_remade(t);
            ++aliases;
        }
        // 动态降档不让 GPU 等待。先移除完整的旧绑定，底层图像交给原有的
        // 提交时间线销毁。跨 4K 时已经等过队列，可以立即归还大块显存。
        auto release=[gpu,n=end-i] {
            for (size_t j=0;j<n;++j) tex_destroy(gpu);
        };
        if (levels) defer_destroy(release);
        else release();
    }
    if (levels) {
        NXLOG_I("xc2.resize","deferred levels=%u images=%u bindings=%u retry=%u mib=%llu",
                levels,images,aliases,misses,(unsigned long long)(bytes>>20));
    } else NXLOG_I("xc2.resize","retired height=%u images=%u bindings=%u retry=%u mib=%llu",
            native?2160u:1440u,images,aliases,misses,(unsigned long long)(bytes>>20));
}

extern "C" void xc_retire_scene_targets(bool native) { xc_retire_targets(native,0); }
extern "C" void xc_retire_dynamic_targets(unsigned levels) {
    if (levels) xc_retire_targets(false,levels);
}
