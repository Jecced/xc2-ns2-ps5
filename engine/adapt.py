#!/usr/bin/env python3
"""由只读的固定版本生成独立 PS5 源码树。只改动明确匹配的文本。"""
import argparse
import devtools
import os
from pathlib import Path
import shutil
import json
from stage import SOURCES
from overlay import overlay
import render
import ps5_device
import cache
import saves
import guard
import package_port
import assists
import navigation
import physical
import streaming
import render_memory
import upscale_recovery
import live_settings
import pacing
import movie
import movie_adec
import home_pause
import movie_crop
import overlap
import vertex_input


def once(text, old, new):
    if text.count(old) != 1:
        raise ValueError(f"上游内容变化，无法唯一定位 {old[:64]}")
    return text.replace(old, new)


def section(text, start, end, new):
    i = text.index(start)
    j = text.index(end, i)
    return once(text, text[i:j], new)


def adapt(path, s, developer=False):
    name = path.name
    if name == "runtime.cpp" and path.parent.name=="core":
        s = '#include "defaults.hpp"\n' + ps5_device.defaults(s,once)
    elif name == "cheats.cpp" and path.parent.name=="core":
        s = assists.controls(s,once)
    elif name == "xc3n2_platform_ps5.cpp":
        s = ps5_device.hardware(s,once,section)
    elif name == "common.cpp" and path.parent.name=="services":
        s = section(s, '    const char* appdata = std::getenv("APPDATA");', '\n}', '    return "save";')
        s = once(s,'    if (!d.empty()) return d;',r"""    if (!d.empty()) {
        std::replace(d.begin(),d.end(),'\\','/');
        return d;
    }""")
        s = '#include "setup_text.hpp"\n' + s
        s = once(s, '        if (want.empty() || lower(want) == "auto") want = controls_language(), from = "controls.ini [tweaks] language";',
                 '''        if (want.empty() || lower(want)=="auto") {
            want=xc::loading::use_chinese()?"zh-Hans":"en-GB";
            from="PS5 system";
        }''')
    elif name == "svc_memory.cpp":
        s = physical.transaction(s, once)
    elif name in ("nvn_gpu.cpp", "api_device.cpp"):
        s = pacing.sync(name, s, once, developer)
        if name == "nvn_gpu.cpp":
            s = render_memory.pressure(render_memory.slots(s, once), once)
    elif name == "api_cmdbuf.cpp" and path.parent.name=="nvn":
        s = render_memory.commands(s, once, section)
    elif name == "nvn_cmd.h" and path.parent.name=="nvn":
        s = '#include <cstdlib>\n' + render_memory.command_header(s, once)
    elif name in ("nvn_texprep.h", "nvn_texprep.cpp", "nvn_replay.cpp"):
        s = streaming.adapt(name, s, once)
        if name == "nvn_replay.cpp":
            s = '#include "sky_probe.hpp"\n#include "scene_load.hpp"\n' + s
            anchor = 'bool end_pass(bool to_pass = false) {'
            s = once(s,anchor,'#include "sky_readback.inc"\n#include "scene_copy.inc"\n\n'+anchor)
            anchor = '    vkCmdEndRendering(F->cb);\n    P.open = false;\n    P.targets_clean = false;'
            s = once(s,anchor,anchor+'''
    if(g_xc_scene_copy.pending) g_xc_scene_copy.capture();
    if(g_xc_sky.pass.stage) {
        g_pass_unsafe=true;
        g_xc_sky.finish();
    }''')
            anchor = 'bool begin_draw(int mode, bool indexed, int index_type, VkPrimitiveTopology* topo_out) {'
            s = once(s,anchor,'#include "sky_draw.inc"\n\n'+anchor)
            anchor = '    if (g_fb_seen || (g_dirty & (kDesc | kPipe))) feedback_prepare(*pl);'
            s = once(s,anchor,'''    SkyReadback::Tag xc_sky_tag{};
    if(xc::sky::request.load(std::memory_order_relaxed)) xc_sky_tag=xc_sky_draw(*pl);
''' + anchor)
            anchor = '    replay_vanilla_bloom_finish_draw();'
            s = once(s,anchor,'''    if(P.ncolor==1 && P.color_fmt[0]==VK_FORMAT_R16G16B16A16_SFLOAT &&
       S.stage[kFragment] && S.color.blend_enable_mask==0) xc_scene_source(*pl,*S.stage[kFragment]);
    if(xc_sky_tag.stage) g_xc_sky.pass=xc_sky_tag;
''' + anchor)
            anchor = '    VkRenderingAttachmentInfo colors[8] = {};'
            s = once(s,anchor,'    bool xc_new_scene[8]{};\n'+anchor)
            anchor = '        const bool fresh = tex_layout(t) == VK_IMAGE_LAYOUT_UNDEFINED;'
            s = once(s,anchor,anchor+'''
        if(tex_vk_format(t)==VK_FORMAT_B10G11R11_UFLOAT_PACK32)
            xc_new_scene[i]=tex_begin_scene_color(t);''')
            anchor = '    vkCmdBeginRendering(F->cb, &ri);'
            s = once(s,anchor,'''    for(uint32_t i=0;i<P.ncolor;++i) {
        if(!xc_new_scene[i]) continue;
        const auto& a=P.color[i];
        const auto size=tex_image_extent(a.tex,0);
        const bool ordinary=colors[i].imageView && !a.level && !a.layer && a.layers==1 &&
            P.samples==1 && colors[i].imageLayout==VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        const bool eligible=xc::sky::can_restore(xc_new_scene[i],colors[i].loadOp==VK_ATTACHMENT_LOAD_OP_LOAD,
            P.color_fmt[i]==VK_FORMAT_B10G11R11_UFLOAT_PACK32,ordinary,
            size.width,size.height,extent.width,extent.height);
        const bool restored=eligible && g_xc_scene_copy.restore(a.tex);
        g_xc_sky.scene_begin(a.tex,i,restored);
    }
''' + anchor)
            anchor = '    if (g_rt_rb_buf) { device().destroy_buffer(g_rt_rb_buf);'
            s = once(s,anchor,'    g_xc_scene_copy.shutdown();\n    g_xc_sky.shutdown();\n'+anchor)
            anchor = 'void replay_abort_submit() {'
            s = once(s,anchor,anchor+'\n    g_xc_scene_copy.cancel();')
    elif name == "nvn_gpu_internal.h":
        anchor = 'void tex_mark_gpu_written(Texture* t);'
        s = once(s,anchor,anchor+'\nvoid tex_note_scene_color(Texture* t);\nbool tex_begin_scene_color(Texture* t);')
    elif name == "nvn_gpu_texture.cpp":
        s = streaming.render_retry(s, once)
        s = '#include "scene_load.hpp"\n#include "resize_targets.hpp"\n' + s
        s = render_memory.resize_texture(s, once)
        s = once(s,'struct TexGpu {','struct TexGpu {\n    xc::sky::SceneLoad xc_scene;')
        anchor = 'void tex_mark_gpu_written(Texture* t) {'
        s = once(s,anchor,'''void tex_note_scene_color(Texture* t) {
    if(auto* g=tex_or_null(t))
        g->xc_scene.extracted(counters().presents.load(std::memory_order_relaxed));
}
bool tex_begin_scene_color(Texture* t) {
    auto* g=tex_or_null(t);
    return g && g->xc_scene.seen && g->xc_scene.first_attachment(
        counters().presents.load(std::memory_order_relaxed),
        g->gpu_written && !t->cpu_dirty.load(std::memory_order_relaxed));
}
''' + anchor)
        anchor = '    ++g->h_gpu_writes;'
        s = once(s,anchor,'''    if(g->xc_scene.seen) g->xc_scene.written(counters().presents.load(std::memory_order_relaxed));
''' + anchor)
    elif name == "nvn_objects.cpp":
        s = cache.pool(s, once)
    elif name == "nvn_gpu_pool.cpp":
        s = cache.memory_log(s, once)
    elif name == "nvn_replay_pbr_hdr.cpp":
        s = '#include "sky_probe.hpp"\n#include "tone_cache.hpp"\n' + s
        anchor = '    if (!is_generic_tm && !is_xc2_tm) return;'
        s = once(s,anchor,anchor+'''
    if(xc::sky::request.load(std::memory_order_relaxed)) xc::sky::tone_shader=fs;''')
        # 只在玩家主动诊断时比较原生泛光，保留原始场景、自动曝光及其余合成。
        s = once(s, '    const float vbloom_scale = extras::pbr_vanilla_bloom_scale();', '''
    if(is_vbloom_extract) {
        if(xc::sky::request.load(std::memory_order_relaxed)) {
            const auto xc_time=xc::sky::now_ms();
            xc::sky::probe.extract(xc_time,[&](unsigned sec,bool cut,unsigned matches,unsigned count) {
                NXLOG_I(kTag, "xc2.sky: sec=%u cut=%d applied=%u extracts=%u shader=%s ubo=%d exp=%.5g threshold=%.5g rt1=%.5g",
                        sec,int(cut),matches,count,fs->hash.c_str(),int(xc_sample_ok),
                        double(xc_sample[3]),double(xc_sample[0]),double(xc_sample[2]));
            });
            const auto& xc_probe=xc::sky::probe;
            if(xc_probe.extracts<=16 || (xc_time-xc_probe.start)%4000<150)
                NXLOG_I(kTag,"xc2.sky.exp: extract=%u ms=%u valid=%d exp=%.6g threshold=%.5g slope=%.5g rt1=%.5g",
                        xc_probe.extracts,unsigned(xc_time-xc_probe.start),int(xc_sample_ok),
                        double(xc_sample[3]),double(xc_sample[0]),double(xc_sample[1]),double(xc_sample[2]));
        } else xc::sky::probe.cut=false;
    }
    const float vbloom_scale = xc::sky::probe.cut ? 0.f : extras::pbr_vanilla_bloom_scale();''')
        s = once(s, '    if (is_vbloom_extract) {\n        // Capture', '''    float xc_sample[4]{};
    bool xc_sample_ok=false;
    if (is_vbloom_extract) {
        // Capture''')
        copy = '                std::memcpy(c3_18, static_cast<const uint8_t*>(hp) + 18u * 16u, sizeof c3_18);'
        s = once(s, copy, copy + '\n                std::memcpy(xc_sample,c3_18,sizeof xc_sample); xc_sample_ok=true;')
        s = once(s, 'void replay_vanilla_bloom_finish_draw() {\n    if (g_vanilla_bloom_draw_scale >= 0.0f) {',
                 '''void replay_vanilla_bloom_finish_draw() {
    if (g_vanilla_bloom_draw_scale >= 0.0f) {
        xc::sky::probe.applied();''')
        s = once(s, """    const bool is_generic_tm = fs && ncolor > 0 && target && extras::hdr_is_tonemap(fs->spirv, fs->hash);
    const bool is_xc2_tm = fs && ncolor > 0 && target && extras::hdr_is_xc2_tonemap(fs->spirv, fs->hash);""", """    if (!fs || !ncolor || !target) return;
    static xc::ps5::ToneCache tone_cache;
    const auto [is_generic_tm,is_xc2_tm] = tone_cache.lookup(
        reinterpret_cast<uintptr_t>(fs)>>4,fs->hash,fs->gen,[&] {
            return xc::ps5::ToneMatch{extras::hdr_is_tonemap(fs->spirv,fs->hash),
                                      extras::hdr_is_xc2_tonemap(fs->spirv,fs->hash)};
        });""")
        # 同一 G-buffer 通道内通常复用深度纹理，保持已有强引用，避免逐次绘制先增再减。
        s = once(s, "        g_scene_depth = replay_host_depth_tex_ref();",
                 "        if (g_scene_depth.get() != depth_tex) g_scene_depth = replay_host_depth_tex_ref();")
    elif name == "nvn_spirv_patch.cpp":
        s = vertex_input.apply(s, once)
    elif name == "nvn_shaders.h":
        anchor = '    void release_stub_spirv(const ShaderInfo* s);'
        s = once(s, anchor, '''    // 仅在整个启动批次独占缓存且所有指针键都已释放时使用。
    bool xc_stubs_empty() const { std::lock_guard lk(lock_); return stubs_.empty(); }
    void xc_drop_boot_stubs() { std::lock_guard lk(lock_); stubs_.clear(); }
''' + anchor)
    elif name == "nvn_pipeline.cpp":
        s = cache.pipeline(s, once, section)
    elif name == "nvn_prewarm.cpp":
        s = cache.key_writer(cache.prewarm(s, once), once)
    elif name == "nvn_gpl.cpp":
        s = cache.first_use(s, once)
        s = vertex_input.prediction(s, once)
    elif name == "gfx.h" and path.parent.name=="nxrt":
        anchor = '    VmaPool stream_tex_pool_ = nullptr;'
        s = once(s,anchor,'    VmaPool resize_pool_ = nullptr;\n'+anchor)
    elif name == "vk_device.cpp":
        s = render.device(s, once)
        s = render_memory.device(s, once)
        s = '#include "first_use.hpp"\n' + s
        anchor = '        features_.graphics_pipeline_library = gp.graphicsPipelineLibraryIndependentInterpolationDecoration == VK_TRUE;'
        s = once(s, anchor, anchor + '\n        xc::ps5::fast_link = gp.graphicsPipelineLibraryFastLinking == VK_TRUE;')
    elif name == "vk_renderer.cpp":
        s = guard.guard(render.renderer(s, once), once)
        s = pacing.renderer(s, once, developer)
    elif name == "pbr_lighting.cpp":
        # 读取 sem_id 会用到第 45 个浮点，原缓冲区实际分配了 256 字节。
        s = once(s, "float out[32] = {};", "float out[64] = {};")
        s = once(s, "s.probe_buf && s.probe_buf.mapped", "s.probe_buf && s.probe_buf.mapped && s.probe_buf.size >= 64 * sizeof(float)")
    elif name == "xc2_weapon_transmog.cpp":
        s = once(s, "g_reload_force.store(true, std::memory_order_acq_rel)",
                 "g_reload_force.store(true, std::memory_order_release)")
    elif name == "fs.cpp" and path.parent.name == "services":
        s = s.replace("%+#llx from the settings object", "%+lld bytes from the settings object")
    elif name == "svc_info.cpp":
        s = once(s, 'GetThreadId(handle 0x%x) -> tid %u", h, t->id',
                 'GetThreadId(handle 0x%x) -> tid %llu", h, static_cast<unsigned long long>(t->id)')
    elif name == "movie_adec.cpp":
        s = movie_adec.adapt(s, once, section)
    elif name == "audio_out.cpp" and path.parent.name == "services":
        s = movie.audio(s, once, section)
    elif name == "video_codec.cpp":
        s = movie.video(s, once, section)
        s = movie.output_pool(s, once, section)
        s = movie.diagnostics(s, once, section)
        s = once(s, "pool image %zux%zu, y0", "pool image %dx%d, y0")
        s = once(s, "pool 0x%llx %zux%zu image", "pool 0x%llx %dx%d image")
    elif name == "play_ui_about.cpp":
        s = once(s, 'ImGui::Text("Built %s %s", __DATE__, __TIME__);',
                 'ImGui::Text("Runtime %s", XC2_BUILD_STAMP);')
    elif name == "fiber_hle.cpp":
        s = s.replace("VOID CALLBACK", "void CALLBACK")
    elif name == "pbr_preset.h":
        s = once(s, "#include <charconv>", "#include <charconv>\n#include <sstream>")
        # SDK libc++ 缺少浮点 from_chars。按经典区域和完整词法单元解析。
        s = section(s, "            const auto endp = token.data()", " && std::isfinite(v)", """            std::istringstream input{std::string(token)};
            input.imbue(std::locale::classic());
            input >> std::noskipws >> v;
            ok = !input.fail() && input.eof()""")
    elif name == "amiibo.h":
        s = s.replace(", std::stop_token stop", "").replace(", std::stop_token", "")
    elif name == "misc.cpp" and path.parent.name == "services":
        # DualSense 无 NFC。保留 IPC 生命周期，明确报告无设备。
        s = section(s, "    std::jthread worker;", "    std::wstring controller_path()", "")
        s = section(s, "        worker.request_stop();", "        std::lock_guard lock(mutex);", "")
        s = section(s, "        const auto path = controller_path();", "\n    }\n};\n\ntemplate <size_t Size>",
                    "        return kNfpNoDevice;")
    elif name == "fs_romfs.cpp":
        # 目录迭代器直接使用 POSIX 路径，避免 Windows 长路径前缀和反斜杠。
        s = section(s, "std::wstring long_path(std::wstring p) {", "// One folder or file of the host tree",
                    "std::wstring long_path(std::wstring p) { return p; }\n\n")
        # 主机的目录迭代器能返回文件名，但 symlink_status 无法读出已有文件的状态。
        s = '#include <dirent.h>\n#include <sys/stat.h>\n#include <cerrno>\n' + s
        s = section(s, "bool scan(Node& dir, std::string& msg) {", "    // std::string's operator<", """
bool scan(Node& dir, std::string& msg) {
    std::string path;
    if (!to_utf8(dir.host, path)) { msg = "invalid path " + shown(dir); return false; }
    std::unique_ptr<DIR, decltype(&closedir)> folder(opendir(path.c_str()), &closedir);
    if (!folder) { msg = "opendir failed " + shown(dir) + " errno " + std::to_string(errno); return false; }
    for (;;) {
        errno = 0;
        auto* e = readdir(folder.get());
        if (!e) {
            if (errno) { msg = "readdir failed " + shown(dir) + " errno " + std::to_string(errno); return false; }
            break;
        }
        Node k;
        k.name = e->d_name;
        if (k.name == "." || k.name == "..") continue;
        k.path = dir.path + "/" + k.name;
        const auto host = path + "/" + k.name;
        if (e->d_type == DT_LNK || k.name.empty() || k.name.size() > kMaxName ||
            k.path.size() > kMaxPath || !to_wide(host,k.host)) {
            msg = "invalid RomFS entry " + k.path;
            return false;
        }
        struct stat st{};
        if (stat(host.c_str(), &st) != 0) {
            msg = "stat failed " + k.path + " errno " + std::to_string(errno);
            return false;
        }
        if (S_ISDIR(st.st_mode)) {
            k.is_dir = true;
            if (!scan(k, msg)) return false;
        } else if (S_ISREG(st.st_mode) && st.st_size >= 0) {
            k.size = static_cast<uint64_t>(st.st_size);
        } else { msg = "unsupported entry " + k.path; return false; }
        dir.kids.push_back(std::move(k));
    }
""")
        s = once(s, "std::ifstream in(long_path(p),", "std::ifstream in(p,")
        for args in ["len, 0x30ull - at", "rel / kFullBlock, blocks - 1ull", "len, 5ull - in_b"]:
            s = once(s, "std::min("+args+")", "std::min<uint64_t>("+args+")")
    elif name == "fs_volume.cpp":
        s = saves.volume(s,once)
    elif name == "save_backup.cpp":
        s = once(s, 'stdfs::relative(it->path(), save_root, e2)', 'it->path().lexically_relative(save_root)')
        s = once(s, '        if (e2) {\n            ec = e2;', '''        if (rel.empty() || rel=="." || rel==".." || rel.starts_with("../") || rel.starts_with("/")) {
            ec = std::make_error_code(std::errc::invalid_argument);
            return false;
        }
        if (e2) {
            ec = e2;''')
        s = once(s, 'CompareFileTime(&a.ftLastWriteTime, &newest) > 0',
                 '(a.ftLastWriteTime.dwHighDateTime > newest.dwHighDateTime || '
                 '(a.ftLastWriteTime.dwHighDateTime == newest.dwHighDateTime && '
                 'a.ftLastWriteTime.dwLowDateTime > newest.dwLowDateTime))')
    elif name == "xc2_stub.cpp":
        s = once(s, "int main(int argc, char **argv)", "int xc2_registered_main(int argc, char **argv)")
        s += '\n#include "launch.hpp"\n'
    elif name == "xc2_boot.cpp":
        s = assists.install(s,once)
        s += '\n#include "native_caption.hpp"\n'
        s = once(s, r'exefs + "\\" + g.file', 'exefs + "/" + g.file')
        s = s.replace("__declspec(dllexport)", '__attribute__((visibility("default")))')
        # 语言、地区和帧率必须在初始化服务前决定，移除桌面启动器的后写覆盖。
        s = section(s, "    // Pacing. The game steps its logic", "    // F11 (see LiveInput)", "")
        entry = "int xc2_rt_main(int argc, char **argv) {"
        s = once(s, entry, entry + """
    if(auto* session=xc::boot::local_session) {
        if(!session->valid() || g_modules || g_module_count) return 2;
    } else {
        if (!g_modules || g_module_count != 7) return 2;
        for (const auto& m : module_table())
            if (!m.file || !m.nx || !m.abi) return 2;
    }""")
        s = s.replace("::GetSystemMetrics(SM_CXSCREEN)", "2560").replace("::GetSystemMetrics(SM_CYSCREEN)", "1440")
        s = section(s, "        // Paint the window background", "    } else {\n        const int hw", "")
    elif name == "xc2_party_switch.cpp":
        # 游戏线程读取两个真实菜单窗口，渲染线程只消费状态。无需开启切队或模拟键盘。
        s = once(s, '#include "xc2_party_switch.h"', '#include "xc2_party_switch.h"\n#include "xc2_nav_overlay.h"')
        s = once(s, "bool g_game_menu_open = false;", "std::atomic<bool> g_game_menu_open{false};")
        s = section(s, "    // The keyboard/mouse prompt style also needs", "    if (c && (feature_on ||",
                    "    // 导航、即时切队和键鼠提示共用一次窗口检查。\n")
        s = once(s, "if (c && (feature_on ||", "if (c && (xc2::nav::enabled() || feature_on ||")
        s = navigation.menu_probe(s, once)
    elif name == "xc2_nav_overlay.cpp":
        # 只挡导航，保留同一回调里的世界参数更新、语音字幕、队伍和按键提示。
        s = once(s, '#include "xc2_nav_overlay.h"', '#include "xc2_nav_overlay.h"\n#include "xc2_party_switch.h"')
        s = once(s, "    draw_toast(c, scale);\n", "")
        s = once(s, "    if (mode <= 0) return;", """    const bool menu_open = xc2::party::main_menu_open();
    static bool was_hidden = false;
    if (menu_open != was_hidden) {
        NXLOG_I(kTag, "menu visibility: %s (mode=%d)", menu_open ? "hidden" : "restored", mode);
        was_hidden = menu_open;
    }
    if (menu_open) return;
    draw_toast(c, scale);
    if (mode <= 0) return;""")
        s = navigation.apply(s, once, section)
    elif name == "xc2_prompts.cpp":
        # PS5 的 Minus 对应触摸板。两张系统提示图集共用同一图形，保留其余布局。
        s = section(s, "// PlayStation Create / Share", "enum GlyphKind {", """// 上宽下窄的触摸板，在 48 和 64 像素的提示里都保留两行触点。
float sd_ps_touchpad(float px, float py) {
    const float half_w = 0.254f - 0.14f * std::clamp(py, -0.14f, 0.14f);
    const float rim = std::fabs(sd_round_box(px, py, 0.f, 0.f, half_w, 0.145f, 0.048f)) - 0.024f;
    const float x = std::fabs(px);
    const float dx = std::min(std::fabs(x - 0.046f), std::fabs(x - 0.138f));
    const float dots = std::hypot(dx, std::fabs(py) - 0.043f) - 0.023f;
    return std::min(rim, dots);
}

""")
        s = once(s, "    kGlyphCreate,", "    kGlyphTouchpad,")
        s = once(s, "case kGlyphCreate:     return sd_ps_create(px, gy);",
                 "case kGlyphTouchpad:   return sd_ps_touchpad(px, gy);")
        s = once(s, "xbox ? kGlyphView : kGlyphCreate;", "xbox ? kGlyphView : kGlyphTouchpad;")
        # PS5 无手柄输入时自动模式仍显示 PS 提示。显式样式、已识别设备和旧 ABXY 选项优先。
        anchor = "            if (pad_kind == 2) return kStylePlayStation;"
        s = once(s, anchor, anchor + "\n            if (pad_kind < 0 && !label_abxy) return kStylePlayStation;")
    elif name == "xc2_native_res.cpp":
        s = '#include "metrics.hpp"\n#include "temporal.hpp"\n' + s
        s = '#include "dynamic_resolution.hpp"\nextern "C" void xc_queue_resize(bool);\n' + s
        anchor = "    g_xc2_live_res.nat_mode.store(ri.mode, std::memory_order_relaxed);"
        s = once(s, anchor, anchor + """
    auto& sizes=xc::ps5::dynamic_resolution;
    sizes.guest_native=sizes.current.load()==xc::ps5::native_4k;
    sizes.supported=!ri.ultrawide && !operation_mode_is_handheld() && ri.rcls<=2 &&
                    !g_xc2_live_res.explicit_scale_at_boot;
    sizes.at60=nxrt::config_get_int("xc2","fps",60)==60;
    if (ri.mode==2 && ri.rcls==2 && ri.w==2560 && ri.h==1440 && sizes.supported &&
        nxrt::config_get_int("xc2","dynamic_60",0)==1 && sizes.at60) {
        sizes.request.store(1440,std::memory_order_release);
        NXLOG_I("xc2","dynamic_60 enabled max=2560x1440");
    }""")
        # 「自动」复用原有的主视图重建及合成目标复位，不套用电脑端的二次缩放。
        anchor = "    bool explicit_native_res_at_boot = false;"
        s = once(s, anchor, anchor + "\n    bool menu_auto = false;")
        anchor = "                                entering_path_a = true;"
        s = once(s, anchor, anchor + """
                                if (g_xc2_live_res.menu_auto) {
                                    // 原生档把主视图缩放基准也写成 1。只重置当前帧会让
                                    // 下一次自动调节从 3840 宽重新起算。恢复底座预设 7 的初始值。
                                    if (nxrt::mem::is_mapped(rtmgr + 0x928, sizeof(float))) {
                                        constexpr float docked_scale = 0.333334f;
                                        std::memcpy(reinterpret_cast<void*>(rtmgr + 0x928), &docked_scale, sizeof(float));
                                    }
                                    g_xc2_live_res.menu_auto=false;
                                    g_xc2_live_res.lock_720.store(lock_render_size());
                                    g_xc2_live_res.rcls.store(0);
                                    g_xc2_live_res.phase=Xc2LiveResState::Phase::Idle;
                                    g_xc2_live_res.has_pending.store(false,std::memory_order_release);
                                }""")
        # 修改主视图的档位、目标宽高及缩放代数。真正的渲染尺寸仍由 rt_rebuild 回报。
        anchor = "        xc2_tick_live_res_on_guest();"
        s = once(s, anchor, """        auto& sizes=xc::ps5::dynamic_resolution;
        if (sizes.target.load(std::memory_order_acquire)>=0) {
            const int h=sizes.target.exchange(-1);
            if (h>=0) {
                auto& live=g_xc2_live_res;
                std::lock_guard<std::mutex> lk(live.req_mu);
                if (!h && live.nat_mode.load()!=0) {
                    live.menu_auto=true;
                    live.phase=Xc2LiveResState::Phase::ApplyPathA;
                    live.has_pending.store(true,std::memory_order_release);
                } else if (h>0) {
                    live.menu_auto=false;
                    live.phase=Xc2LiveResState::Phase::Idle;
                    live.has_pending.store(false,std::memory_order_release);
                    live.lock_720=false;
                    live.nat_w=xc::ps5::DynamicResolution::width(h);
                    live.nat_h=h;
                    live.rcls=h>1440?1:2;
                    live.effective_rcls=h>1440?0:2;
                    live.nat_mode.store(2,std::memory_order_release);
                    live.nat_scale_gen.fetch_add(1,std::memory_order_release);
                }
                if (sizes.crosses_native(h)) xc_queue_resize(h==2160);
                NXLOG_I("xc2","resolution request=%d dynamic=%d",h,int(sizes.request.load()!=0));
            }
        }
""" + anchor)
        # 生成本帧投影时还看不到本帧的渲染结果。与回放共用 PS5 设置，不能读电脑端的旧选项。
        s = section(s, "// True when the upscaler the runtime is actually running", "// Render context singleton", """
static bool upscaler_is_spatial() {
    return xc::ps5::temporal_mode.load() == 0;
}

""")
        anchor = "                    if (d[0] != last_rw"
        s = once(s, anchor, "                    if (main_rt) xc::ps5::note_render(d[0],d[1]);\n" + anchor)
    elif name == "taau.cpp":
        s = '#include "temporal.hpp"\n' + s
        s = once(s, "    p.max_weight = f.max_weight", """    p.flags |= uint32_t(xc::ps5::anti_ghost.load()) << 8;
    p.max_weight = f.max_weight""")
    elif name == "fsr1_spatial.h":
        anchor = '    void shutdown();'
        s = once(s, anchor, anchor + '''
    void release_targets_idle() { free_target(easu_img_); free_target(rcas_img_); }''')
    elif name == "output_pass.h":
        anchor = '    void shutdown();'
        s = once(s, anchor, anchor + '''
    void release_spatial_idle() { fsr_.release_targets_idle(); }''')
    elif name == "fsr1_spatial.cpp":
        s = '#include "detail_log.hpp"\n#include "temporal.hpp"\n' + s
        s = once(s, "    return rcas_img_.img.view;", """
    xc::ps5::spatial_last_ms = xc::ps5::clock_ms();
    if (frames_ == 1 || (frames_ % 600 == 0 && ::xc::ps5::detailed_log()))
        NXLOG_I("xc2.spatial", "FSR1 dispatch input=%ux%u out=%ux%u", in_view.width, in_view.height, out.width, out.height);
    return rcas_img_.img.view;""")
    elif name == "output_pass.cpp":
        s = '#include "detail_log.hpp"\n' + s
        s = once(s, "    if ((p.fsr1 || p.nis) && origin_ok", """
    if (p.fsr1 && ::xc::ps5::detailed_log()) {
        static unsigned reports = 0;
        if ((reports++ % 600) == 0)
            NXLOG_I("xc2.spatial", "FSR1 requested src=%ux%u dst=%ux%u origin=%d",
                     unsigned(cw), unsigned(ch), upw, uph, int(origin_ok));
    }
    if ((p.fsr1 || p.nis) && origin_ok""")
    elif name == "api_dlss_replay.cpp":
        s = '#include "guide_state.hpp"\n#include "guide_record.hpp"\n' + s
        # 动态档为 FSR 预留最大输入纹理。准备、抖动、运动向量和有效区域仍按本帧尺寸计算。
        s = '#include "dynamic_resolution.hpp"\n' + s
        a = s.index("    if (!ensure(n, n.sdk[0], in,", s.index("bool run_sdk("))
        b = s.index("    VkDescriptorSet set =", a)
        alloc = s[a:b]
        for i in range(3):
            alloc = once(alloc, f"n.sdk[{i}], in,", f"n.sdk[{i}], allocation,")
        s = once(s, s[a:b], """
    const bool dynamic = u==Upscaler::Fsr3 && xc::ps5::dynamic_resolution.request.load() &&
        out.width==2560 && out.height==1440 && in.width<=out.width && in.height<=out.height;
    const VkExtent2D allocation = dynamic ? out : in;
""" + alloc)
        s = once(s, "void feed_framegen(Frame& f,", '#include "guide_replay.inc"\n\nvoid feed_framegen(Frame& f,')
        s = once(s, "    if (!extras::framegen_requested()) return;", """
    guide_replay.capture(f, n, prep, in, jitter, reset, depth_inverted);
    if (!extras::framegen_requested()) return;""")
        s = once(s, "void dlss_replay_shutdown() {", "void dlss_replay_shutdown() {\n    guide_replay.shutdown();")
        s = once(s, "constexpr size_t kCacheMax = 20;", "constexpr size_t kCacheMax = 4;")
        s = once(s, "        device().destroy_image(n.cache.front().img);", """
        gfx::Image old = n.cache.front().img;
        gpu::defer_destroy([old]() mutable { device().destroy_image(old); });""")
        s = once(s, "    // the built-in upscaler\n", """
    // PS5 帧生成使用独立的呈现路径。切回内置算法后释放 SDK 专用的四张纹理。
    if (mode != 2 && n.sdk[0].img) {
        for (Img& image : n.sdk) retire(image);
        n.sdk_valid = false;
        NXLOG_I("xc2.memory", "retire FSR inputs and output");
    }
    // the built-in upscaler
""")
        s = once(s, "            blit_out(f, n.sdk[3].img, out, ro);", """
            if (h.img[0].img || h.img[1].img) {
                for (Img& image : h.img) retire(image);
                NXLOG_I("xc2.memory", "retire TAAU history");
            }
            blit_out(f, n.sdk[3].img, out, ro);""")
        s = '#include "scene.hpp"\n#include "temporal.hpp"\nextern "C" void fsr3_destroy();\n' + s
        s = 'extern "C" bool xc_fsr_active();\nextern "C" void xc_fsr_retry();\n' + s
        s = once(s, "    Upscaler u = s.upscaler;", """
    static const bool probe = config_get_bool("ps5", "temporal_probe", false);
    if (probe) xc::ps5::probe_temporal();
    const bool cut = xc::ps5::temporal_cut.exchange(false);
    const bool selected = xc::ps5::temporal_dirty.exchange(false);
    if (selected) xc_fsr_retry();
    const bool changed = selected || cut;
    if (cut) {
        static unsigned cuts=0;
        if (++cuts<=8 || cuts%100==0) NXLOG_I("xc2.temporal","scene reset count=%u",cuts);
    }
    if (changed) {
        ++g_upscaler_gen;
        xc::ps5::reset_requested = true;
    }
    const int mode = xc::ps5::temporal_mode.load();
    static xc::ps5::IdleFsr idle;
    if (idle.release(n.recovery.sdk_blocked?1:mode,xc::ps5::vamm_mib.load(),xc::ps5::dmem_failures.load()) && xc_fsr_active()) {
        // 只在渲染线程执行，避免在来宾内存锁下等待图形队列。
        std::lock_guard<std::mutex> lk(device().queue_mutex());
        fsr3_destroy();
        NXLOG_I("xc2.memory", "release idle FSR context vamm=%u MiB failures=%u",
            xc::ps5::vamm_mib.load(),xc::ps5::dmem_failures.load());
    }
    Upscaler u = mode == 2 ? Upscaler::Fsr3 : mode == 0 ? Upscaler::Bilinear : Upscaler::Taau;""")
        s = once(s, "\n    p.out_color = n.sdk[0].img.view;", """
    if (!(e.net->flags & kDlssFlagDepthInverted)) p.depth_ratio[0] *= -1.0f;
    p.out_color = n.sdk[0].img.view;""")
        s = once(s, "kDlssFlagMvJittered) && h.valid)",
                 "kDlssFlagMvJittered) && (h.valid || n.sdk_valid) && !p.reset && n.gen == g_upscaler_gen.load())")
        s = once(s, "            n.sdk_valid = true;", """            n.sdk_valid = true;
            h.prev_jitter[0] = jx;
            h.prev_jitter[1] = jy;""")
        s = once(s, "    tf.max_weight = s.max_weight;", """    tf.max_weight = s.max_weight;
    auto report = [&](int actual) {
        const int old = xc::ps5::temporal_active.exchange(actual);
        if (old != actual || n.evals % 600 == 0)
            NXLOG_I("xc2.memory", "vamm=%u MiB peak=%u MiB failures=%u",
                xc::ps5::vamm_mib.load(),xc::ps5::vamm_peak_mib.load(),xc::ps5::dmem_failures.load());
        if (old != actual || changed || n.evals % 600 == 0)
            NXLOG_I("xc2.temporal", "request=%d active=%d level=%d input=%ux%u out=%ux%u inverted=%d jitter=%+.3f,%+.3f mv_jittered=%d",
                mode, actual, xc::ps5::anti_ghost.load(), in_img.width, in_img.height,
                out_img.width, out_img.height, int(tf.depth_inverted), double(tf.jitter[0]), double(tf.jitter[1]),
                int((net.flags & kDlssFlagMvJittered) != 0));
    };""")
        for arg, actual in (("u", "2"), ("active", "tf.spatial ? 0 : 1")):
            store = f"g_in_use.store(static_cast<int>({arg}), std::memory_order_relaxed);"
            s = once(s, store, store + f" report({actual});")
        s = once(s, "is not available (its DLLs, or Streamline not started)", "dispatch unavailable")
        s = once(s, "    extras::Taau::shutdown();", "    fsr3_destroy();\n    extras::Taau::shutdown();")
        anchor = "    // the SDK upscalers' inputs (also frame generation's)"
        s = once(s, anchor, "    if (p.reset != 0 || (reset && h.valid)) xc::ps5::reset_requested=true;\n" + anchor)
        s = upscale_recovery.apply(s, once)
    elif name == "nvn_framegen.cpp":
        s = '#include "scene.hpp"\n' + s
        s = section(s, "    static const bool v = extras::framegen_requested()", "\n}",
                    "    return xc::ps5::want_scene.load();")
        s = once(s, "    const bool eval = s.after_eval;", "")
        s = once(s, "again || !eval ||", "again ||")
        s = once(s, "!presented || !extras::framegen_running()", "!presented")
    elif name == "nvn_a2b_off.cpp":
        # 只替换按钮图集使用的 RGBA 编码入口。未接入的 ASTC 功能仍报告不可用。
        s = section(s, "a2b_status a2b_encode_bc7(", '}  // extern "C"', "")
    elif name == "nvn_hdr_ui.cpp":
        s = '#include "scene.hpp"\n' + s
        s = once(s, "hudless_want_every_frame(wanted ||", "hudless_want_every_frame(xc::ps5::want_scene.load() || wanted ||")
    elif name == "frame_limiter.cpp" and path.parent.name=="gfx":
        s = '#include "render_budget.hpp"\n' + once(s,"    const double fps = effective_fps();",
            "    const double fps = xc::ps5::boundary.fifo ? 0.0 : effective_fps();")
    elif name == "play.cpp" and path.parent.name == "play":
        head, tail = s.split("void frame_boundary_tick() {")
        tail = once(tail, "st.limiter.begin_frame_nohook();",
                    "st.limiter.begin_frame_nohook(); xc::ps5::boundary.paced=true;")
        # 提前提交时两个主循环边界之间可能还没有送显。只补时钟，不重复入队。
        tail = once(tail, "    if (!extras::pace_boundary_due()) return;", """    if (!extras::pace_boundary_due()) {
        auto& gate=xc::ps5::boundary;
        auto* ll=extras::lowlat();
        if (gate.fill_gap(extras::pace_in_main(),ll && ll->paces_frames())) {
            st.limiter.begin_frame_nohook();
            extras::pace_boundary_done();
            gate.paced=true;
        }
        return;
    }""")
        s = '#include "render_budget.hpp"\n' + head + "void frame_boundary_tick() {" + tail
        s = '#include "target.hpp"\n#include "menu_pad.hpp"\n' + s
        key = "    c.prompt_confirm = st.pad_cfg_prompt_confirm.load(std::memory_order_relaxed);"
        s = once(s, key, key + "\n    xc::ps5::apply_layout(c,xc::ps5::layout.load());")
        anchor = "    st.vib[hand][0].store(v.amp_low);"
        s = once(s, anchor, """    if (v.amp_low>=st.vib[1-hand][0].load()) xc::ps5::low_hz=v.freq_low;
    if (v.amp_high>=st.vib[1-hand][1].load()) xc::ps5::high_hz=v.freq_high;
""" + anchor)
    elif name == "xc2_frame_rate.cpp":
        s = pacing.motion(s, once)
        s = '#include "detail_log.hpp"\n#include "render_budget.hpp"\n#include "scene.hpp"\n#include "xc2_game_state.h"\n' + s
        # 只在逐帧交接期间延长跟随窗口，减小五帧均值受在途帧抖动和单侧截断的影响。
        s = once(s, "limiter->recent_mean_ms(5, 250.0)",
                 "limiter->recent_mean_ms(xc::ps5::fifo_clock.load(std::memory_order_relaxed) ? 20 : 5, 250.0)")
        s = once(s, "    c->v[0].f[0] = step / static_cast<float>(iv);",
                 """    auto& gate=xc::ps5::boundary;
    if (is_limiter) ++gate.polls;
    if (lr==mb+0xb865bc) gate.sample(step);
    c->v[0].f[0] = xc::ps5::render_period(step,is_limiter,
        xc::ps5::render_margin_s.load(std::memory_order_relaxed),gate.release) / static_cast<float>(iv);""")
        s = once(s, "        nxrt::play::frame_boundary_tick();", """        bool field=false;
        bool event=false;
        if (xc2::game::main_base()) {
            auto state=xc2::game::field_state().block;
            field=state==xc2::game::FieldBlock::None;
            event=state==xc2::game::FieldBlock::Event;
            xc::ps5::note_scene(state==xc2::game::FieldBlock::GameStatePaused ||
                state==xc2::game::FieldBlock::NoGameState,event);
        }
        auto& gate=xc::ps5::boundary;
        gate.begin();
        static const auto budget=nxrt::config_get_int("xc2","render_margin_us",1200);
        static const bool handoff=budget>0 && nxrt::config_get_bool("xc2","fifo_pacing",true);
        if (handoff) {
            const auto now=uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(
                std::chrono::steady_clock::now().time_since_epoch()).count());
            if (!gate.start) gate.start=now;
            if (now-gate.start>=1000000000ull) {
                XC_DETAIL_I("xc2.clock","frames=%u external=%u polls=%u steps=%u ratio=%.4f fifo=%u event=%d",
                    gate.frames,gate.handed,gate.polls,gate.steps,gate.seconds*1e9/(now-gate.start),gate.synced,int(event));
                gate={};
                gate.start=now;
            }
            auto* outer=nxrt::play::limiter();
            const auto ok=xc::ps5::pace_scene(field,event,xc::ps5::ui_paused.load(),
                nxrt::frame_limiter_unpaced(),nxrt::media::is_movie_playing());
            const bool eligible=ok && outer && xc::ps5::margin_us(1,outer->effective_fps(),true);
            gate.fifo=eligible &&
                xc::ps5::fresh_present(now,xc::ps5::fifo_stamp.load(std::memory_order_relaxed));
            gate.continuous=gate.fifo;
        }
        nxrt::play::frame_boundary_tick();
        const bool synced=gate.paced && gate.fifo;
        gate.synced+=synced;
        xc::ps5::fifo_clock.store(synced,std::memory_order_relaxed);
        gate.fifo=false;
        auto* limiter=nxrt::play::limiter();
        const bool playing=xc::ps5::pace_scene(field,event && synced,xc::ps5::ui_paused.load(),
            nxrt::frame_limiter_unpaced(),nxrt::media::is_movie_playing());
        const int us=xc::ps5::margin_us(budget,limiter?limiter->effective_fps():0,playing);
        gate.finish(synced,us);
        ++gate.frames;
        gate.handed+=gate.release;
        float prev=xc::ps5::render_margin_s.exchange(us*0.000001f,std::memory_order_relaxed);
        if ((prev>0)!=(us>0)) NXLOG_I("xc2.pace","field margin_us=%d event=%d",us,int(event));""")
        s = once(s, '(std::max)(1LL, nxrt::config_get_int', 'std::max<int64_t>(1, nxrt::config_get_int')
    elif name in ("xc2_live_input.cpp", "xc2_freecam.cpp"):
        s = '#include "desktop_keys.hpp"\n' + s
        s = s.replace('CreateDirectoryA(', 'CreateDirectoryW(')
        s = s.replace("::GetForegroundWindow()", "nullptr")
        if name == "xc2_live_input.cpp":
            s = section(s, "    // mouse -> touch (HANDOVER", "    // gamepad: play mode", "")
            s = ps5_device.live_controls(s, once, section)
    elif name == "port_plat_ps5.h":
        s = s.replace('"PPSA89208"', '"UNASSIGNED"').replace('"port-ps5"', '"xc2-ns2-ps5"')
        s = s.replace('"port.ini"', '"xc2ns2.ini"').replace('"port"', '"xc2ns2"')
    elif name == "xc3n2_overlay_ps5.cpp":
        nx = path.parents[2] / "xc2/third_party/fefw-recomp/runtime/src/gfx/overlay.cpp"
        s = overlay(s, nx.read_text(encoding="utf-8"), once, section)
        s = render.menu(s, once, section)
    elif name == "windows.h" and path.parent.name == "win32_compat":
        # 让查询与实际保留的虚拟窗口覆盖相同的 128 GiB。
        s = once(s, "a >= 0x2800000000ULL && a < 0x4000000000ULL", "xc3n2_vamm_contains(a)")
        s = once(s, "int xc3n2_vamm_contains(uint64_t addr);", "int xc3n2_vamm_contains(uint64_t addr);\nuint64_t xc2_vamm_end(void);")
        s = once(s, "0x4000000000ULL - a", "xc2_vamm_end() - a")
        s = s.replace("inside PS5 W3 [160, 256) GiB", "in the reserved guest window")
    elif name == "xc3n2_memory_ps5.cpp":
        s = render_memory.physical(s, once)
        # 保持上游启动日志和早期初始化记录中的作者声明。
        s = '#include "vamm_commit.hpp"\n#include "scene_table.hpp"\n#include "temporal.hpp"\n' + s
        a = s.index("int xc3n2_vamm_commit(")
        b = s.index("int xc3n2_vamm_decommit(", a)
        fn = s[a:b]
        fn = section(fn, "    for (uint64_t u = u0;", "        int64_t phys = 0;", """
    if (!size) return 1;
    auto undo = [&](uint64_t u, int64_t phys) {
        if (sceKernelMunmap(reinterpret_cast<void *>(static_cast<uintptr_t>(u)), kVammUnit) != 0) {
            NXLOG_E("vamm", "rollback unmap failed");
            vamm_ready = false;
            return false;
        }
        const int rc = sceKernelReleaseDirectMemory(phys, kVammUnit);
        if (rc != 0 || !vamm_reserve_unit_locked(u)) {
            NXLOG_E("vamm", "rollback release/reserve failed rc=%d", rc);
            vamm_ready = false;
        }
        return true;
    };
    auto allocate = [&](uint64_t u) -> bool {
""")
        fn = once(fn, "            size_t avail = 0;", """            ++xc::ps5::dmem_failures;
            size_t avail = 0;""")
        fn = section(fn, "        g_vamm_units.emplace(", "#else", """
        // 映射已成功但页表登记也可能缺内存。撤销当前单元，其余本轮新增单元由外层回退。
        if(!relief.record([&]{return g_vamm_units.emplace(u,VammUnit{phys,0}).second;})) {
            undo(u,phys);
            ++xc::ps5::dmem_failures;
            return false;
        }
        return true;
    };
    const bool ok = xc::ps5::commit_units(g_vamm_units,u0,u1,kVammUnit,allocate,undo,
        [&](uint64_t u) { return vamm_mask(u, addr, end); });
    xc::ps5::track_commit(unsigned(g_vamm_units.size() >> 4));
    return ok;
""")
        s = s[:a] + fn + s[b:]
        s = once(s, "            g_vamm_units.erase(it);",
                 "            g_vamm_units.erase(it);\n            xc::ps5::vamm_mib = unsigned(g_vamm_units.size() >> 4);")
        # 增强版会预留两个 60 GiB 的区间。只允许在成功预留的地址内提交物理内存。
        s = once(s, "kVammEnd   = 0x4000000000ULL;", "kVammEnd   = kVammBase + nxrt::mem::kAliasSize;")
        s = once(s, "kVammBase  = 0x2800000000ULL;", "kVammBase  = 0x4800000000ULL;")
        s = once(s, "int xc3n2_vamm_contains(uint64_t addr) {", """uint64_t xc2_vamm_end(void) { return kVammEnd; }
int xc_scene_probe(uint64_t owner,uint64_t node,uint32_t* words) {
    using namespace xc::ps5::scene_table;
    Result result;
    {
        std::lock_guard lk(g_vamm_mu);
        result=probe(owner,node,words,
            [](uint64_t a){return a>=kVammBase && a<kVammEnd;},
            [](uint64_t a,uint64_t n){return vamm_ready && mapped(g_vamm_units,kVammBase,kVammEnd,a,n);});
    }
    if(result==Result::pending || result==Result::rebound) {
        static std::atomic<unsigned> retries{},repairs{};
        const bool fixed=result==Result::rebound;
        const auto n=1+(fixed?repairs:retries).fetch_add(1,std::memory_order_relaxed);
        if(n<=4 || (n&(n-1))==0)
            NXLOG_W("xc2.scene","%s stage=%s count=%u",fixed?"rebound":"deferred",words?"node":"root",n);
    }
    return result==Result::pending?0:result==Result::original?2:1;
}
int xc3n2_vamm_contains(uint64_t addr) {""")
        s = s.replace("[0x28_0000_0000, 0x40_0000_0000) (PS5 W3 [144,256) GiB)", "[0x48_0000_0000, 0x68_0000_0000)")
        s = once(s, "bool g_vamm_inited = false;", "bool g_vamm_inited = false, vamm_ready = false;")
        s = once(s, '    NXLOG_I("vamm", "VAMM window', '''    vamm_ready = fail == 0;
    NXLOG_I("vamm", "VAMM window''')
        s = s.replace("    vamm_init_locked();", """    vamm_init_locked();
    if (!vamm_ready || addr < kVammBase || addr >= kVammEnd || size > kVammEnd - addr) return 0;""")
        s = once(s, 'if (!vamm_reserve_unit_locked(u)) NXLOG_W("vamm", "re-reserve 0x%llx failed", (unsigned long long)u);',
                 'if (!vamm_reserve_unit_locked(u)) { vamm_ready = false; NXLOG_E("vamm", "re-reserve 0x%llx failed", (unsigned long long)u); return 0; }')
        s = once(s, "uint64_t g_heap_size = 0;", "std::atomic<uint64_t> g_guest_hi{0};\nuint64_t g_heap_size = 0;")
        s = s.replace("g_heap_size = 0;\n        g_heap_committed", "g_heap_size = 0;\n        g_guest_hi.store(0);\n        g_heap_committed")
        s = once(s, "uint64_t heap_reserved()", "uint64_t heap_granted() { return g_guest_hi.load(); }\nuint64_t heap_reserved()")
        for fn, action in [("heap_commit", "if (offset + size > g_guest_hi.load()) g_guest_hi.store(offset + size);"),
                           ("heap_decommit", "if (offset + size >= g_guest_hi.load()) g_guest_hi.store(offset);")]:
            i = s.index("    g_heap_epoch.fetch_add", s.index("bool " + fn + "("))
            s = s[:i] + "    " + action + "\n" + s[i:]
    elif name == "xc3n2_stubs_ps5.cpp":
        s = movie.terminate(s, once, section)
        s = '#include <stdint.h>\nextern "C" uint64_t xc2_vamm_end(void);\n' + s
        s = section(s, "uint64_t alias_base() {", "void release_alias_guard()", """uint64_t alias_base() { return xc2_vamm_end() - kAliasSize; }
""")
        s = once(s, "void framegen_hudless(VkCommandBuffer, VkImage, VkImageView, VkFormat, VkExtent2D) {}",
                 """void framegen_hudless(VkCommandBuffer cmd, VkImage im, VkImageView view, VkFormat fmt, VkExtent2D ext) {
    xc::ps5::scene_cmd=cmd;
    xc::ps5::scene=im;
    xc::ps5::scene_view=(fmt==VK_FORMAT_B8G8R8A8_UNORM || fmt==VK_FORMAT_R8G8B8A8_UNORM) ? view : VK_NULL_HANDLE;
    xc::ps5::scene_extent=ext;
}""")
        # 目标 SDK libc 自带这两个函数。避免旧平台兼容层覆盖它们。
        s = once(s, "int fork(void) { errno = ENOSYS; return -1; }", "")
        s = once(s, "long pathconf(const char *path, int name) { (void)path; (void)name; return 4096; }", "")
        s = '#include "options.hpp"\n' + s
        s = once(s, "void framegen_present_begin(VkCommandBuffer, VkExtent2D, VkExtent2D, const int *, bool, bool) {}",
                 "void framegen_present_begin(VkCommandBuffer, VkExtent2D, VkExtent2D src, const int *, bool, bool again) { xc::ps5::repeat=again; xc::ps5::monitor.source_w=src.width; xc::ps5::monitor.source_h=src.height; }")
        # 不依赖 XC3 的设备回调，保留独立心跳，卡死时只读原子状态。
        s = '#include "flight.hpp"\n' + s
        s = once(s, 'static std::atomic<std::string (*)()> g_ps5_gpu_ckpt_fn{nullptr};',
                 'static std::string xc2_report() { return xc::ps5::flight.report(); }\n'
                 'static std::atomic<std::string (*)()> g_ps5_gpu_ckpt_fn{xc2_report};')
        s = section(s, 'extern "C" void __real__ZN4nxrt3gfx', 'extern "C" const char *xc3n2_ps5_writable_root', "")
        s = section(s, "std::string crash_build_report(const os::", "namespace mem {", "")
        s = s.replace(", nxrt::CancelToken", "")
    elif name == "config.h" and "dav1d" in path.parts:
        s = s.replace("HAVE_IO_H 1", "HAVE_IO_H 0").replace("HAVE_UNISTD_H 0", "HAVE_UNISTD_H 1")
        s = s.replace("HAVE_POSIX_MEMALIGN 0", "HAVE_POSIX_MEMALIGN 1")
    if (name.startswith("xc3n2_") and name.endswith(".cpp")) or name == "windows.h":
        s = s.replace("xc3n2-ps5", "xc2-ns2-ps5").replace("xc3n2.ini", "xc2ns2.ini")
        s = s.replace('"xc3n2"', '"xc2ns2"').replace("Xenoblade Chronicles 3", "Xenoblade Chronicles 2")
        s = s.replace("xc3n2_boot.log", "xc2ns2_boot.log")
    s = home_pause.apply(path, package_port.apply(path, s, once, section), once)
    if name=="api_device.cpp" and path.parent.name=="nvn":
        s = '#include "detail_log.hpp"\n' + once(s,'NXLOG_I("nvn.gprof",','XC_DETAIL_I("nvn.gprof",')
    s = movie_crop.apply(path, s, once)
    if path.parent.name=="nvn":
        s = overlap.apply(name,s,once)
        s = pacing.present_view(name,s,once)
        if name=="nvn_present.cpp":
            # 目标纹理耗尽时可能连最后一张画面都取不到，不能依赖成功送显才退档。
            for check in ("tex_gpu(t)", "rend->begin_frame(&fi)"):
                s=once(s,f"if (!{check}) return;",f"if (!{check}) {{ xc_finish_resize(); return; }}")
            s = 'extern "C" void xc_finish_resize();\n' + once(s,
                "    present_batch_done(pre, merged);",
                "    present_batch_done(pre, merged);\n    xc_finish_resize();")
    s = live_settings.apply(path,s,once)
    if developer:
        return pacing.turns(name, s, once)
    return devtools.release(path,s,once,section)


def prepare(source, output):
    mode = os.environ.get('XC_DEVTOOLS','0')
    if mode not in ('0','1'):
        raise ValueError('XC_DEVTOOLS 只接受 0 或 1')
    pins = {k: v[1] for k, v in SOURCES.items()}
    manifest = source / "sources.json"
    if json.loads(manifest.read_text(encoding="utf-8")) != pins:
        raise ValueError("源码清单不匹配")
    if output.exists() and not (output / ".xc-generated").is_file():
        raise ValueError("请使用新的生成目录")
    if not output.exists():
        shutil.copytree(source, output)
        (output / ".xc-generated").write_text("xc2-ns2-ps5\n", encoding="utf-8")
    for p in source.rglob("*"):
        if not p.is_file() or p.suffix not in (".h", ".cpp"): continue
        if p.is_relative_to(source / "ps5base/third_party"): continue
        if p.name != "tex_patch.h" and p.parts[-3:]!=("include","nxrt","gfx.h") and not any(k in p.parts for k in ("src", "ps5", "dav1d")): continue
        original = p.read_text(encoding="utf-8", errors="surrogateescape")
        updated = adapt(p, original, mode=='1')
        dst = output / p.relative_to(source)
        if dst.read_text(encoding="utf-8", errors="surrogateescape") != updated:
            dst.write_text(updated, encoding="utf-8", newline="\n")
    (output/'.xc-mode').write_text(mode+'\n', encoding='utf-8', newline='\n')


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("source", type=Path)
    p.add_argument("output", type=Path)
    args = p.parse_args()
    prepare(args.source, args.output)
