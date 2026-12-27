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
    g_xc_sky.note_scene(src[0],a.width,a.height);
}

// 在绘制之前读取真实输入，避免帧末同一纹理已被下一次模糊或合成覆盖。
SkyReadback::Tag xc_sky_draw(const ProgLayout& pl) {
    const auto* fs=S.stage[kFragment];
    if(!fs || !S.ncolor) return {};
    auto& probe=g_xc_sky;
    auto& w=probe.window;
    const auto id=xc::sky::request.load(std::memory_order_relaxed);
    const auto present=counters().presents.load(std::memory_order_relaxed);
    if(w.present!=present || w.start!=id) w.tick(id,xc::sky::now_ms(),present);
    if(!w.selected || w.taken>=32) return {};
    const auto& h=fs->hash;
    // 跟踪同一个真实场景目标的各次写入，包括多附件的几何和光照阶段。
    if(w.taken<16) for(unsigned i=0;i<S.ncolor;++i) {
        if(!S.color_tex[i] || S.color_tex[i]->id!=probe.scene_id) continue;
        const auto& b=S.blend[i];
        const bool blended=(S.color.blend_enable_mask&(1u<<i))!=0;
        const char* role=!blended?"scene-write":b.dst_rgb==NVN_BLEND_FUNC_ONE?"scene-add":"scene-mix";
        SkyReadback::Tag tag{w.frame,w.ms,role};
        tag.slot=i;
        std::snprintf(tag.hash,sizeof tag.hash,"%.16s",h.c_str());
        return tag;
    }
    if(S.ncolor!=1 || !S.color_tex[0]) return {};
    Texture* out=S.color_tex[0].get();
    const char* stage=nullptr;
    bool inputs=false;
    if(h=="931dc23486c3f879" || h=="60e9f029daba9f13") {
        stage="extract";inputs=true;w.blur=true;
    } else if(w.blur && h=="7f43f36e5aa00367") {
        stage="blur";w.blur=false;
    } else if(fs==xc::sky::tone_shader) {
        stage="tone";inputs=true;
    } else if(out->b.width==1 && out->b.height==1) {
        stage="meter";
    } else if(w.in_phase==1 && w.taken<10 && out->b.width>=64 &&
              tex_vk_format(out)==VK_FORMAT_R16G16B16A16_SFLOAT) {
        stage="hdr";
    } else return {};
    SkyReadback::Tag tag{w.frame,w.ms,stage};
    std::snprintf(tag.hash,sizeof tag.hash,"%.16s",h.c_str());
    if(!inputs || (P.open && targets_match())) return tag;
    end_pass();
    unsigned seen=0;
    for(const BindingDesc& d:pl.bindings) {
        if(d.type!=VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER) continue;
        const TexResolved r=resolve_texture(d);
        auto* t=r.tex;
        if(!t || t==out || !tex_gpu(t) || tex_is_depth(t) || t->cpu_dirty.load()) continue;
        const auto view=make_target(t,r.view,r.has_view);
        if(view.level!=0 || view.layer!=0) continue;
        probe.sample(t,tag,int(d.binding));
        if(++seen==10) break;
    }
    return tag;
}
