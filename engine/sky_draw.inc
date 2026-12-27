// SPDX-License-Identifier: GPL-3.0-or-later
// 在绘制之前读取真实输入，避免帧末同一纹理已被下一次模糊或合成覆盖。
SkyReadback::Tag xc_sky_draw(const ProgLayout& pl) {
    const auto* fs=S.stage[kFragment];
    if(!fs || S.ncolor!=1 || !S.color_tex[0]) return {};
    auto& probe=g_xc_sky;
    auto& w=probe.window;
    const auto id=xc::sky::request.load(std::memory_order_relaxed);
    const auto present=counters().presents.load(std::memory_order_relaxed);
    if(w.present!=present || w.start!=id) w.tick(id,xc::sky::now_ms(),present);
    if(!w.selected || w.taken>=32) return {};
    Texture* out=S.color_tex[0].get();
    const auto& h=fs->hash;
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
