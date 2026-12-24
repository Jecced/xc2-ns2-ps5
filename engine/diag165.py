# SPDX-License-Identifier: GPL-3.0-or-later
"""仅在显式指定 XC_DIAG165=1 时向个人 3.0.1 生成树加入只读观测点。"""


def sites(target, once):
    out = []
    for stem, hooks in {
        "0068": [("4e2340", "0x71004e244cULL; f_710077a1c0(c);", "1,c->x[19],0")],
        "00a0": [("7886a0", "", "2,c->x[0],0")],
        "00c1": [("916ed0", "0x7100916fa8ULL; f_71009103f0(c);", "3,c->x[20],c->x[0]")],
        "00c2": [
            ("91c8b0", "a = c->x[19] + 1072ULL; wr64(a, c->x[11]);  }", "4,c->x[19],c->x[11]"),
            ("91c9d0", "", "5,c->x[0],c->x[2]"),
            ("91f430", "", "6,c->x[0],c->x[2]"),
            ("922810", "", "7,c->x[1],c->x[2]"),
            ("922900", "", "8,c->x[1],0"),
            ("922ba0", "L_7100922bc0:", "9,c->x[19],0"),
        ],
    }.items():
        path = target / ("c_" + stem + ".cpp")
        s = path.read_text(encoding="utf-8")
        s = once(s, '#include "funcs.h"', '#include "funcs.h"\nextern "C" void xc_probe165(uint32_t,uint64_t,uint64_t);')
        for pc, key, args in hooks:
            mark = f"void f_7100{pc}(Ctx *__restrict c) {{"
            start = s.index(mark)
            end = s.index("\n}", start)
            key = key or mark
            s = s[:start] + once(s[start:end], key, key + "\n  xc_probe165(" + args + ");") + s[end:]
        path.write_text(s, encoding="utf-8", newline="\n")
        out.append(path)
    return out


def runtime(path, s, once):
    if '#include "event_text.hpp"' in s:
        key = 'if (kind!=EventRead::none) {'
        s = '#include "diag165_state.hpp"\n' + once(s, key, key + """
                    if (kind==EventRead::movie)
                        xc165::arm(key=="/stream/movie/mv01220100.webm");""")
    if path.name == "xc2_boot.cpp":
        s = '#define XC_DIAG165 1\n' + s
        key = 'NXLOG_I("boot", "window %dx%d (%s, %s)",'
        s = once(s,key,'NXLOG_I("xc2.d165","ready target=mv01220100 samples=4 window_limit=12");\n        '+key)
    if path.name in ("nvn_present.cpp", "nvn_replay.cpp", "vk_renderer.cpp"):
        namespace = "namespace nxrt::gfx {" if path.name=="vk_renderer.cpp" else "namespace nxrt::nvn::be::gpu {"
        s = once(s, "\n"+namespace+"\n", '\n#include "diag165_gpu.hpp"\n'+namespace+"\n")
    if path.name == "nvn_replay.cpp":
        key = "    if (g_trace_frame == -2) {"
        s = once(s, key, """    xc165::gpu.start(counters().presents.load(),f.cb,device(),vkdev());
""" + key)
        key = "    DrawOccScope() : on(draw_occ_begin(&q)), dp_on(replay_workbench_draw_begin(&dp_saved)) {}"
        s = once(s, key, """    unsigned q165{};
    bool active165{};
    DrawOccScope() : on(draw_occ_begin(&q)), dp_on(replay_workbench_draw_begin(&dp_saved)) {
        if (!on && F && xc165::gpu.recording && g_occ_active<0 && !g_xfb_active)
            active165=xc165::gpu.begin_query(F->cb,q165);
    }""")
        key = "        if (on) draw_occ_end(q);"
        s = once(s, key, "        if (active165) vkCmdEndQuery(F->cb,xc165::gpu.pool,q165);\n"+key)
        key = "    if (g_trace) {\n        char a[96], b[96], c[96];"
        s = once(s, key, """    if (xc165::gpu.recording) {
        auto& probe=xc165::gpu;
        ++probe.total;
        if (probe.used<probe.maxDraw) {
            auto& d=probe.draws[probe.used++];
            Texture* t=P.ncolor?S.color_tex[0].get():nullptr;
            d.id=t?t->id:0;
            d.window=t && hudless_is_window_texture(t);
            probe.window_draws+=d.window;
            auto depth=effective_depth(P);
            d.test=depth.test; d.write=depth.write; d.depth=unsigned(depth.func);
            d.mask=S.chmask.mask[0]; d.blend=S.color.blend_enable_mask; d.query=~0u;
            for (int i=0;i<4;i++) { d.sc[i]=S.sc[0][i]; d.vp[i]=S.vp[0][i]; }
            std::snprintf(d.vs,sizeof(d.vs),"%.12s",S.stage[kVertex]?S.stage[kVertex]->hash.c_str():"-");
            std::snprintf(d.fs,sizeof(d.fs),"%.12s",S.stage[kFragment]?S.stage[kFragment]->hash.c_str():"-");
        }
    }
""" + key)
        key = "void trace_snap_after_draw() {"
        s = once(s, key, key + """
    auto& probe=xc165::gpu;
    if (probe.recording && F && S.ncolor==1 && !g_xfb_active && g_occ_active<0 &&
        S.color_level[0]==0 && S.color_layer[0]==0) {
        auto* t=S.color_tex[0].get();
        if (t && hudless_is_window_texture(t) && tex_copy_source_ok(t)) {
            auto e=tex_image_extent(t,0);
            auto fmt=tex_vk_format(t);
            if (probe.can_copy(fmt,e.width,e.height,'W')) {
                end_pass();
                auto layout=tex_layout(t);
                tex_transition(t,*F,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
                probe.copy(F->cb,tex_image(t),e.width,e.height,fmt,'W',t->id);
                tex_transition(t,*F,layout);
            }
        }
    }""")
    if path.name=="nvn_present.cpp":
        key = "        tex_transition(t, f, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);"
        s = once(s, key, """        if (xc165::gpu.recording && tex_copy_source_ok(t)) {
            auto size165=tex_image_extent(t,0);
            auto fmt165=tex_vk_format(t);
            if (xc165::gpu.can_copy(fmt165,size165.width,size165.height,'C')) {
                tex_transition(t,f,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
                xc165::gpu.copy(f.cb,tex_image(t),size165.width,size165.height,fmt165,'C',t->id);
            }
        }
""" + key)
    if path.name=="vk_renderer.cpp":
        key = "    if (slot.pending_capture) {"
        s = once(s,key,"    xc165::gpu.flush(slot.fence,*s.dev,s.vk());\n"+key)
        key = "    fg.begin(s,slot.cmd,t.image);"
        s = once(s,key,key+"""
    if (xc165::gpu.recording) {
        if (s.capture_supported && xc165::gpu.can_copy(s.format,s.extent.width,s.extent.height,'D')) {
            barrier(slot.cmd,t.image,kColorAtt,kTransferSrc);
            xc165::gpu.copy(slot.cmd,t.image,s.extent.width,s.extent.height,s.format,'D',0);
            barrier(slot.cmd,t.image,kTransferSrc,kColorAtt);
        }
        xc165::gpu.seal(slot.cmd,slot.fence);
    }""")
    return s
