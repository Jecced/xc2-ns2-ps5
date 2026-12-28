// SPDX-License-Identifier: GPL-3.0-or-later
// 不申请历史纹理或描述符。只放大本帧的有效颜色区域，保持其余输出和后续 UI 绘制。
bool xc_direct_color(Frame& f,Texture* src,Texture* dst,const Region& c,const Region& o,
                     VkExtent2D in,VkExtent2D out) {
    if (src==dst || gpu::tex_is_depth(src) || !blit_dst_ok(gpu::tex_vk_format(dst))) return false;
    VkFormatProperties props{};
    vkGetPhysicalDeviceFormatProperties(device().physical(),gpu::tex_vk_format(src),&props);
    if (!(props.optimalTilingFeatures&VK_FORMAT_FEATURE_BLIT_SRC_BIT)) return false;
    auto bounds=[](const Region& r,VkExtent2D size,VkOffset3D (&p)[2]) {
        p[0]={int32_t(std::lround(r.x*r.sc)),int32_t(std::lround(r.y*r.sc)),0};
        p[1]={std::min(r.img_w,p[0].x+int32_t(size.width)),std::min(r.img_h,p[0].y+int32_t(size.height)),1};
        return p[0].x>=0 && p[0].y>=0 && p[1].x>p[0].x && p[1].y>p[0].y;
    };
    VkImageBlit b{};
    if (!bounds(c,in,b.srcOffsets) || !bounds(o,out,b.dstOffsets)) return false;
    b.srcSubresource={VK_IMAGE_ASPECT_COLOR_BIT,c.level,c.layer,1};
    b.dstSubresource={VK_IMAGE_ASPECT_COLOR_BIT,o.level,o.layer,1};
    gpu::tex_ensure_current(dst,f);
    const auto a=gpu::tex_image(src),z=gpu::tex_image(dst);
    if (!a || !z || a==z) return false;
    gpu::memory_barrier(f.cb);
    gpu::tex_transition(src,f,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    gpu::tex_transition(dst,f,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    gpu::tex_mark_gpu_written(dst);
    const auto filter=(props.optimalTilingFeatures&VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT)?
        VK_FILTER_LINEAR:VK_FILTER_NEAREST;
    vkCmdBlitImage(f.cb,a,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,z,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,1,&b,filter);
    gpu::memory_barrier(f.cb);
    gpu::tex_transition(src,f,gpu::tex_sampled_layout(src));
    gpu::hudless_note_scene_drawn();
    return true;
}
