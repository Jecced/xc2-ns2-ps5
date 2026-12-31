// SPDX-License-Identifier: GPL-3.0-or-later
// 高亮提取的 128 是主场景色，129 是另一张同规格的光照纹理。130 为
// 深度，131 为跨帧高亮历史。只标记主场景，不干预另外三个输入。
void xc_scene_source(const ProgLayout& pl,const ShaderInfo& fs) {
    if(fs.hash!="931dc23486c3f879" && fs.hash!="60e9f029daba9f13") return;
    Texture* src[2]{};
    for(const BindingDesc& d:pl.bindings) {
        if(d.type!=VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER || d.nvn_stage!=kFragment ||
           (d.binding!=128 && d.binding!=129)) continue;
        const auto r=resolve_texture(d);
        auto* t=r.tex;
        if(!t || t->layers!=1 || t->b.depth>1 || t->b.samples>1 ||
           tex_vk_format(t)!=VK_FORMAT_B10G11R11_UFLOAT_PACK32) return;
        const auto view=make_target(t,r.view,r.has_view);
        if(view.level || view.layer || view.layers!=1) return;
        src[d.binding-128]=t;
    }
    if(!src[0] || !src[1] || same_image(src[0],src[1])) return;
    const auto a=tex_image_extent(src[0],0), b=tex_image_extent(src[1],0);
    if(a.width!=b.width || a.height!=b.height || a.width<320 || a.height<180) return;
    tex_note_scene_color(src[0]);
    g_xc_scene_copy.queue(src[0]);
}
