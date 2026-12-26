"""复用 XC2 上游的 HUD 绘制与纹理上传，保留 PS5 平台的手柄菜单。"""


def overlay(ps5, nx, once):
    ps5 = '#include "package.hpp"\n#include "home_art.hpp"\n' + ps5
    # 启动署名从第一帧游戏输出开始计时，完整保留上游的显示、淡出和原文。
    ps5 = once(ps5, '    if (!s.toast_done) {',
               '    if (!s.toast_done && !xc::pack::preparing.load()) {')
    ps5 = once(ps5, '    const bool show_hud = (s.hud_pos > 0);',
               '    const bool show_hud = (s.hud_pos > 0) && !xc::pack::preparing.load();')
    ps5 = once(ps5, '    att.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;',
               '    att.loadOp = xc::pack::preparing.load() ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD;')
    ps5 = '#include "extras/nav_ribbon.h"\n#include "scene.hpp"\n' + ps5
    # 启动署名沿用原文字与时长，作为底部居中的一行文字，不创建右下角浮窗。
    start = ps5.index("        const float pad = 24.0f * ui_scale;", ps5.index("    void draw_boot_toast("))
    end = ps5.index("    void update_scale(", start)
    ps5 = once(ps5, ps5[start:end], """        const auto text=legal_notice.toast_text;
        const auto size=ImGui::CalcTextSize(text);
        const float x=std::max(0.f,(float(f.extent.width)-size.x)*.5f);
        const float y=std::max(0.f,float(f.extent.height)-size.y-24.f*ui_scale);
        auto* draw=ImGui::GetForegroundDrawList();
        draw->AddText({x+ui_scale,y+ui_scale},ImGui::GetColorU32(ImVec4(0.f,0.f,0.f,alpha)),text);
        draw->AddText({x,y},ImGui::GetColorU32(ImVec4(.93f,.87f,.70f,alpha)),text);
    }

""")

    def part(a, b):
        i = nx.index(a)
        return nx[i:nx.index(b, i)]

    canvas = part("inline ImU32 rgba_to_imu32", "\n}\n}") + "\n}\n"
    canvas += part("void HudCanvas::rect_filled(", "struct Overlay::Impl")
    members = part("    std::mutex hud_mu;", "    std::mutex picker_mu;")
    members += """
    extras::NavRibbonPass nav_ribbon;
    RibbonSink ribbon_sink;
"""
    ps5 = once(ps5, "    s.backend_ready = true;", """    s.backend_ready = true;
    ::xc::ps5::route_available=ctx.renderer->frames_in_flight() <= 3 && s.nav_ribbon.init(*ctx.device);""")
    ps5 = once(ps5, "struct Overlay::Impl {", canvas + "struct Overlay::Impl {\n" + members)
    ps5 = once(ps5, "    if (impl_->backend_ready) ImGui_ImplVulkan_Shutdown();",
               part("    {\n        std::lock_guard<std::mutex> tlk(impl_->hud_tex_mu);",
                    "    impl_->nav_ribbon.shutdown();") +
               "    impl_->nav_ribbon.shutdown();\n    ::xc::ps5::route_available=false;\n    if (impl_->backend_ready) ImGui_ImplVulkan_Shutdown();")
    ps5 = once(ps5, "&& !show_kbd) return;", "&& !show_kbd && !s.has_hud_cb.load()) return;")
    draw = part("    s.ribbon_sink.active = false;", "    if (show_counter) s.draw_counter")
    draw = draw.replace("hud_on && !kb_on", "s.has_hud_cb.load() && !show_kbd && !show_menu")
    # 沿用上游的场景深度、逐帧槽位和目标格式。每帧先清空，避免导航关闭后残留。
    draw = draw.replace("&s.ribbon_sink", "::xc::ps5::route_available ? &s.ribbon_sink : nullptr")
    render = part("        if (s.nav_ribbon_ok &&", "        ImGui_ImplVulkan_RenderDrawData(")
    render = render.replace("s.nav_ribbon_ok", "::xc::ps5::route_available").replace("target_fmt", "f.format")
    ps5 = once(ps5, "    if (!dd || dd->TotalVtxCount == 0) return;",
               "    if (!dd || (!dd->TotalVtxCount && !s.ribbon_sink.active)) return;")
    ps5 = once(ps5, "    ImGui_ImplVulkan_RenderDrawData(dd, f.cmd);",
               render + "    if (dd->TotalVtxCount) ImGui_ImplVulkan_RenderDrawData(dd, f.cmd);")
    # 加载画面和署名共用前景绘制列表，最后提交署名，避免被全屏进度页遮住。
    toast = "    if (show_toast) s.draw_boot_toast(f, toast_alpha);\n"
    ps5 = once(ps5, toast, "")
    ps5 = once(ps5, "    ImGui::Render();", draw + toast + "    ImGui::Render();")
    ps5 = ps5 + "\nnamespace nxrt::gfx {\n" + part("void Overlay::set_hud_callback(", "void Overlay::set_picker(") + """
// 桌面资源选择器和 PBR 编辑器依赖鼠标，不在手柄菜单中注册。
void Overlay::set_picker(PickerCallbacks) {}
void Overlay::toggle_picker() {}
bool Overlay::picker_open() const { return false; }
void Overlay::set_pbr_panel_open(bool) {}
bool Overlay::wants_cursor() const { return false; }
bool Overlay::wants_text_input() const { return keyboard_open(); }
""" + nx[nx.index("uint64_t Overlay::create_hud_texture_bc("):]
    # 上传之前预留所有权记录，分配失败时不会遗留纹理。退出加载页后再等最后一帧使用完。
    ps5 = once(ps5, "    if (!s.hud_tex_sampler) {", """    if (::xc::pack::preparing.load())
        s.hud_textures.reserve(s.hud_textures.size()+1);
    if (!s.hud_tex_sampler) {""")
    return once(ps5, "    impl_->hud_cb = std::move(fn);", """    impl_->hud_cb = std::move(fn);
    if (!impl_->hud_cb && ::xc::pack::preparing.load()) {
        const auto id=::xc::art::loading_texture.exchange(0);
        if(id && impl_->ctx.device) {
            std::lock_guard<std::mutex> tlk(impl_->hud_tex_mu);
            auto& textures=impl_->hud_textures;
            for(auto it=textures.begin();it!=textures.end();++it) {
                if(reinterpret_cast<uint64_t>(it->ds)!=id) continue;
                impl_->ctx.device->wait_idle();
                if(impl_->backend_ready) ImGui_ImplVulkan_RemoveTexture(it->ds);
                if(it->img) impl_->ctx.device->destroy_image(it->img);
                textures.erase(it);
                NXLOG_I(kTag,"released loading cover");
                break;
            }
        }
    }""")
