// SPDX-License-Identifier: GPL-3.0-or-later
// 原生高亮提取只读场景色。在该通道结束、泛光加回之前保存干净的底图。
// 全部复制走同一 GPU 队列，不等栅栏，不把画面读回 CPU。
struct SceneCopy {
    gfx::Buffer buffer{};
    VkDeviceSize capacity{};
    Ref<Texture> pending;
    VkImage source{};
    xc::sky::CleanFrame saved;
    uint64_t retry_after{};
    unsigned failures{};

    static uint64_t frame() { return counters().presents.load(std::memory_order_relaxed); }
    static uint64_t epoch() { return xc::ps5::coverage_scene.load(std::memory_order_relaxed); }
    static VkBufferImageCopy region(VkExtent3D e) {
        VkBufferImageCopy r{};
        r.imageSubresource={VK_IMAGE_ASPECT_COLOR_BIT,0,0,1};
        r.imageExtent=e;
        return r;
    }
    void queue(Texture* t) {
        if(!pending && t && !t->vpool && frame()>=retry_after)
            pending=Ref<Texture>::share(t);
    }
    bool reserve(VkDeviceSize bytes) {
        if(buffer && capacity>=bytes) return true;
        gfx::Buffer next{};
        if(device().create_buffer(bytes,VK_BUFFER_USAGE_TRANSFER_SRC_BIT|VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                                   gfx::MemoryUse::GpuOnly,&next,"xc2 pre-bloom scene")!=VK_SUCCESS) {
            retry_after=frame()+120;
            NXLOG_W(kTag,"xc2.sky.copy: allocation failed bytes=%llu failures=%u; keep load",
                    static_cast<unsigned long long>(bytes),++failures);
            return false;
        }
        if(buffer) {
            gfx::Buffer old=buffer;
            defer_destroy([old]() mutable {device().destroy_buffer(old);});
        }
        buffer=next;
        capacity=bytes;
        NXLOG_I(kTag,"xc2.sky.copy: capacity=%llu",static_cast<unsigned long long>(bytes));
        return true;
    }
    void transfer_barrier(bool reading) {
        VkBufferMemoryBarrier b{VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER};
        b.buffer=buffer.buffer;
        b.size=VK_WHOLE_SIZE;
        b.srcQueueFamilyIndex=b.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;
        b.srcAccessMask=reading?VK_ACCESS_TRANSFER_WRITE_BIT:
            (VK_ACCESS_TRANSFER_READ_BIT|VK_ACCESS_TRANSFER_WRITE_BIT);
        b.dstAccessMask=reading?VK_ACCESS_TRANSFER_READ_BIT:VK_ACCESS_TRANSFER_WRITE_BIT;
        vkCmdPipelineBarrier(F->cb,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,
                             0,0,nullptr,1,&b,0,nullptr);
    }
    void capture() {
        auto hold=std::move(pending);
        auto* t=hold.get();
        saved.ready=false;
        if(!F || P.open || !t || t->destroyed.load() || !tex_copy_source_ok(t) ||
           !tex_copy_dest_ok(t) || tex_vk_format(t)!=VK_FORMAT_B10G11R11_UFLOAT_PACK32) return;
        const auto e=tex_image_extent(t,0);
        if(e.depth!=1 || !e.width || !e.height || !reserve(VkDeviceSize(e.width)*e.height*4)) return;
        const auto old=tex_layout(t);
        const auto r=region(e);
        source=tex_image(t);
        transfer_barrier(false);
        tex_transition(t,*F,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
        vkCmdCopyImageToBuffer(F->cb,source,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,buffer.buffer,1,&r);
        tex_transition(t,*F,old);
        saved.saved(frame(),epoch(),e.width,e.height);
    }
    bool restore(Texture* t) {
        if(!F || P.open || !buffer || !saved.ready || !tex_copy_dest_ok(t) ||
           tex_image(t)!=source || tex_layout(t)!=VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL) return false;
        const auto e=tex_image_extent(t,0);
        if(e.depth!=1 || !saved.consume(frame(),epoch(),e.width,e.height)) return false;
        const auto r=region(e);
        transfer_barrier(true);
        tex_transition(t,*F,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        vkCmdCopyBufferToImage(F->cb,buffer.buffer,source,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,1,&r);
        tex_transition(t,*F,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
        return true;
    }
    void cancel() {
        pending=Ref<Texture>{};
        source=VK_NULL_HANDLE;
        saved={};
    }
    void shutdown() {
        cancel();
        if(buffer) device().destroy_buffer(buffer);
        buffer={};
        capacity=retry_after=failures=0;
    }
};
SceneCopy g_xc_scene_copy;
