#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""对照两个独立的引擎目录，防止正式版误带自动控制或丢掉正常提交和输入。"""
from pathlib import Path
import sys


def check(work, dev):
    port = Path(work) / "port"
    assert (port / ".xc-mode").read_text(encoding="utf-8").strip() == str(int(dev))
    base = port / "ps5base/ps5"
    title = port / "xc2/xc2/src"
    rt = port / "xc2/third_party/fefw-recomp/runtime/src"
    stub = (base/"xc3n2_stubs_ps5.cpp").read_text(encoding="utf-8")
    assert stub.index("xc::storage::prepare(") < stub.index("::mkdir(wroot") < stub.index("chdir(wroot)")
    assert '::mkdir("/data/xc2-ns2-ps5"' not in stub
    runtime = (rt/"core/runtime.cpp").read_text(encoding="utf-8")
    assert runtime.index("config_load_file(xc::storage::config(") < runtime.index("xc::storage::save_path(") < runtime.index("xc::saves::library.boot(")
    bloom = (rt/"gfx/nvn/nvn_replay_pbr_hdr.cpp").read_text(encoding="utf-8")
    assert "const float vbloom_scale = extras::pbr_vanilla_bloom_scale();" in bloom
    assert "xc::sky::probe" not in bloom
    replay = (rt/"gfx/nvn/nvn_replay.cpp").read_text(encoding="utf-8")
    assert "g_xc_sky" not in replay and "sky_readback.inc" not in replay
    # 只有切换成功后才重置。上一段没有变化的值也要在新命令缓冲的首绘写入。
    split = replay.split("if (!split_flush(*F)) return;", 1)[1].split("\n}", 1)[0]
    for required in ("g_topo = VK_PRIMITIVE_TOPOLOGY_MAX_ENUM;", "g_restart_valid = false;",
                     "g_vb_bound_in_cb = false;", "g_bound_pipeline = VK_NULL_HANDLE;",
                     "g_pushed0.cb = VK_NULL_HANDLE;", "g_sets_cb = VK_NULL_HANDLE;",
                     "invalidate_bound_state();", "g_dirty = kAllDirty;", "g_vb_dirty_mask = 0xFFFF;"):
        assert required in split, (dev, required)
    assert replay.index("tex_begin_scene_color(t)") < replay.index("tex_mark_gpu_written(t);")
    assert replay.index("xc::sky::can_restore(") < replay.index("g_xc_scene_copy.restore(") < replay.index("vkCmdBeginRendering(F->cb, &ri)")
    assert replay.index("vkCmdEndRendering(F->cb);") < replay.index("g_xc_scene_copy.capture();")
    assert "g_xc_scene_copy.cancel();" in replay and "g_xc_scene_copy.shutdown();" in replay
    assert "colors[i].loadOp=VK_ATTACHMENT_LOAD_OP_CLEAR;" not in replay
    assert "xc_scene_source(*pl,*S.stage[kFragment])" in replay
    gpu = (rt/"gfx/nvn/nvn_gpu_texture.cpp").read_text(encoding="utf-8")
    assert "g->xc_scene.written(" in gpu and "g->xc_scene.extracted(" in gpu
    # 开发和正式构建都从源头去掉了启动浮字，没有计时器、单独提交或配置残留。
    overlay = (base/"xc3n2_overlay_ps5.cpp").read_text(encoding="utf-8")
    for marker in ("draw_boot_toast", "toast_started", "toast_done", "toast_t0", "toast_alpha",
                   "show_toast", "legal_notice.toast_text", "show_boot_credit", "show_port_credit"):
        assert marker not in overlay, (dev, marker)
    assert "if (!show_menu && !show_hud && !show_kbd && !s.has_hud_cb.load()) return;" in overlay
    assert "s.handle_shortcuts(keyboard_open() || xc::pack::preparing.load());" in overlay
    assert "port_legal_notice_init_state(&legal_notice," in overlay
    assert overlay.index("cb(canvas);") < overlay.index("ImGui::Render();")
    release = overlay[overlay.index("loading_texture.exchange(0)"):overlay.index("void Overlay::set_picker(")]
    assert release.index("it->ds)!=id") < release.index("wait_idle()") < release.index("RemoveTexture(")
    assert release.index("RemoveTexture(") < release.index("destroy_image(") < release.index("textures.erase(")
    for part in ("xc3n2_stubs_ps5.cpp", "xc3n2_memory_ps5.cpp"):
        source = (base/part).read_text(encoding="utf-8")
        assert "port_legal_notice_format_banner(" in source and "show_boot_credit" not in source
    menu = (Path(__file__).resolve().parents[1]/"engine/menu.inc").read_text(encoding="utf-8")
    assert 'ImGui::TextDisabled("PS5 Port  |  %s",legal_notice.credit_url)' in menu and "show_port_credit" not in menu
    # 已撤下的旧实验在两种构建中都不能进入高频路径。上游普通等待和帧边界继续生效。
    for path, keep, removed in [
        (rt/"gfx/nvn/api_dlss_replay.cpp", "if (selected) xc_fsr_retry();", ("fsr_warm", "xc_fsr_reserve")),
        (port/"ffx/fsr3.cpp", "fsr3_dispatch(", ("xc_fsr_reserve", "reserve ready")),
        (rt/"kernel/kernel_sync.cpp", "t0 + wt.spin", ("field_spin", "main_cv_us", "wait_ticks(")),
        (rt/"kernel/thread.cpp", "occ_tag_main(*t)", ("field_main_id",)),
        (title/"fps/xc2_frame_rate.cpp", 'config_get_int("xc2","render_margin_us",1200)',
         ("margin_limit_us", "margin_feedback")),
    ]:
        code = path.read_text(encoding="utf-8")
        assert keep in code and not any(k in code for k in removed), (path, dev)
    for path, required, special in [
        (base/"xc3n2_platform_ps5.cpp", ["scePadReadState", "apply_motors"], ["cmd_input.txt", "exit.flag"]),
        (base/"xc3n2_stubs_ps5.cpp", ["home.stalled", "flight.report()"], ["exit.flag"]),
        (base/"xc3n2_overlay_ps5.cpp", ["s.handle_shortcuts"], ["/snap.flag"]),
        (title/"fps/xc2_frame_rate.cpp", ["gate.begin()", "gate.finish(synced,us)", "fresh_present(now,", "motion_clock.advance(",
                                            "motion_plan", "planned_span.store("],
         ["gate.sample(step)", "++gate.polls", "xc2.clock", "gate.synced+=synced", "xc::turn::mark("]),
        (title/"input/xc2_live_input.cpp", ["menu_pad.poll", "routed.navigation", "poll_leader_chord"],
         ["start_scripted_presses(", "XC2_PAD_SWAP", "XC2_PAD_ALL", "route_record(out)", "xc::turn::arm()"]),
        (title/"xc2_boot.cpp", ["xc2::fps::arm_frame_boundary", "xc2::diag::arm_all"],
         ['getenv("XC2_PRESS")', 'getenv("XC2_ROUTE")']),
        (title/"diag/xc2_probes.cpp", ["lock_render_size()", "0x844120"], ["XC2_MODEL_PROBE", "XC2_SETTINGS_SCAN"]),
        (rt/"gfx/vk_renderer.cpp", ["output_lock.lock()", "output_lock.unlock()", "fg.end();"],
         ["s.trace.mark(", "PaceTrace trace;", "TurnProbe turns", "s.turns.sample("]),
        (rt/"gfx/nvn/nvn_present.cpp", ["media::movie_tick()", "if (!again)", "fg_hudless_present("],
         ["shot_wanted(", "shot_frames"]),
        (rt/"gfx/nvn/nvn_gpu.cpp", ["xc::ps5::publish_completed", "planned_span.exchange(", "MotionScope motion(span)"], ["RenderSlotScope"]),
        (rt/"gfx/nvn/api_device.cpp", ["wait_serial(slot_serial"], ["trace_slot"]),
        (rt/"services/fs_romfs.cpp", ["xc::pack::read(", "if (ms>=100)"], ["bench_enabled", "EventRead"]),
        (title/"env/xc2_world_env_debug.cpp", ["world_env_debug_set_snapshot", "g_env_dbg_orig_applet_update(c)"],
         ["world_env_debug_pop_cmd", "world time/weather debug hook armed"]),
        (title/"xc2_nav_overlay.cpp", ["draw_beacon(", "draw_edge_arrow(", "show_banner"],
         ["nav_debug", "NAV map=%u"]),
    ]:
        s = path.read_text(encoding="utf-8")
        for key in required:
            assert key in s, (path, key)
        for key in special:
            assert (key in s) == dev, (path, key, dev)


if __name__ == "__main__":
    check(sys.argv[1], False)
    if sys.argv[2] == "--release-only":
        print("正式版输入、渲染、读取和监测路径检查通过")
    else:
        check(sys.argv[2], True)
        print("正式版与开发版输入、渲染、读取和监测路径隔离通过")
