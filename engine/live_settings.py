# SPDX-License-Identifier: GPL-3.0-or-later
"""把成功保存的选项接到实际使用这些值的线程。"""


def apply(path, s, once):
    name=path.name
    if name=="nvn_gpu.cpp":
        s=once(s,"    static const int ahead = [] {","    static const int boot_ahead = [] {")
        s=once(s,"    if (ahead == 0 || on_render_thread()) {","""    const int ahead=xc::ps5::live_settings.lead(boot_ahead);
    if (ahead == 0 || on_render_thread()) {""")
        # 等待使用本次提交的快照。改变设置不能让旧等待条件变成 pending < 0。
        s=once(s,"g->pcv.wait(lk, [] { return g->presents_pending < ahead; });",
               "g->pcv.wait(lk, [ahead] { return g->presents_pending < ahead; });")
    elif name=="api_device.cpp" and path.parent.name=="nvn":
        s=once(s,"if (slot_serial && wait_on)",
               "if (slot_serial && (wait_on || xc::ps5::live_settings.ahead.load()==1))")
    elif name=="nvn_replay.cpp":
        s=once(s,"    return on;\n}\nuint64_t g_snap_draws",
               "    return on || xc::ps5::live_settings.ahead.load()==1;\n}\nuint64_t g_snap_draws")
    elif name=="common.cpp" and path.parent.name=="services":
        # 服务层的 profile() 返回长期引用。每种语言构造一次不可变副本，防止改写
        # 其他线程还在使用的账号、目录、程序信息。系统语言继续按启动时的规则解析。
        s=once(s,"    return g_prof;\n}", """    const int idx=xc::ps5::live_settings.language.load();
    if (idx<0 || idx>=int(sizeof(xc::ps5::game_languages)/sizeof(const char*))) return g_prof;
    static TitleProfile localized[sizeof(xc::ps5::game_languages)/sizeof(const char*)];
    static bool ready[sizeof(xc::ps5::game_languages)/sizeof(const char*)]{};
    if (!ready[idx]) {
        const char* code=idx?xc::ps5::game_languages[idx]:(xc::loading::use_chinese()?"zh-Hans":"en-GB");
        Language requested{},pick{};
        localized[idx]=g_prof;
        localized[idx].language=parse_language(code,requested) &&
            supported_or_sibling(requested,g_prof.supported_languages,pick)?pick:Language::AmericanEnglish;
        ready[idx]=true;
        NXLOG_I("services","live language %s",language_code(localized[idx].language));
    }
    return localized[idx];
}""")
    elif name=="xc2_nav_overlay.cpp":
        s=once(s,"    static const NavStrings s = []() -> NavStrings {","    {")
        s=once(s,"    }();\n    return s;\n}\n\nuint32_t resolve_ribbon_color",
               "    }\n}\n\nuint32_t resolve_ribbon_color")
        return s
    elif name=="xc2_boot.cpp":
        # 3.0.1 在默认档启动时也预装回调，避免运行中修改已注册的函数表。
        s=once(s,'        if (nxrt::config_get_int("xc2", "fps", 0) > 0) {\n            xc2::exposure::arm_301(main_base);\n        }',
               '        xc2::exposure::arm_301(main_base);')
        return s
    elif name=="xc2_manual_exposure.cpp":
        key="static void wrap_env_update_7b02c0(::Ctx* c) {"
        s=once(s,key,key+"""
    if (xc::ps5::live_settings.rate.load()==0) {
        if (g_orig_7b02c0) g_orig_7b02c0(c);
        return;
    }""")
    elif name=="xc2_frame_rate.cpp":
        s=clock(s,once)
    else:
        return s
    return '#include "live_settings.hpp"\n'+s


def clock(s,once):
    key="static void host_vsync_period_301(::Ctx *c) {"
    s=once(s,key,"static nxrt::GuestFn xc_default_period=nullptr;\n"+key+"""
    if (xc::ps5::live_settings.rate.load()==0) {
        if (xc_default_period && xc_default_period!=host_vsync_period_301) xc_default_period(c);
        else {
            // 没有原始回调时仍返回一次刷新周期，由游戏自己的间隔决定步长。
            c->v[0].u64[0]=c->v[0].u64[1]=0;
            c->v[0].f[0]=1.0f/60.0f;
        }
        return;
    }""")
    s=once(s,"    if (fps <= 0) return;\n    if (!has_300_slot) {","""    if (has_300_slot && fps<=0) return;
    if (!has_300_slot) {
        xc_default_period=nxrt::fn_lookup(main_base+0xba1320);
        xc::ps5::live_settings.rate.store(int(fps));
        const double default_cap=limiter ? limiter->target_fps() : 0.;
        if (!xc_default_period) NXLOG_W("xc2","original frame period not registered");""")
    s=once(s,"const float init_step = static_cast<float>(1.0 / static_cast<double>(fps));",
           "const float init_step = fps>0 ? float(1.0/double(fps)) : 1.0f/30.0f;")
    s=once(s,"if (fps==60 && main_base==0x7100000000ULL) {","if (main_base==0x7100000000ULL) {")
    s=once(s,"const bool active=xc::ps5::boundary.release && !xc::ps5::game_paused",
           "const bool active=xc::ps5::live_settings.rate.load()==60 && xc::ps5::boundary.release && !xc::ps5::game_paused")
    s=once(s,"        if ((!follow && cutscene_fps <= 0) || !limiter) return;","        if (!limiter) return;")
    s=once(s,"std::thread([main_base, fps, cutscene_fps, follow, limiter] {",
           "std::thread([main_base, fps, cutscene_fps, follow, limiter, default_cap] {")
    key="                const int64_t want_fps = (in_cutscene && cutscene_fps > 0 && cutscene_fps < fps) ? cutscene_fps : fps;"
    s=once(s,key,"""                const int64_t requested=xc::ps5::live_settings.rate.load();
                const int64_t want_fps=(in_cutscene && cutscene_fps>0 && cutscene_fps<requested) ?
                    cutscene_fps : requested;
                const bool rate_changed=want_fps!=cur_fps;""")
    for api in ("nxrt::set_present_interval_hz", "nxrt::services::viapi::set_display_vsync_hz"):
        s=once(s,api+"(static_cast<double>(cur_fps));",
               api+"(xc::ps5::live_settings.interval(int(cur_fps)));")
    s=once(s,"                    limiter->set_target_fps(static_cast<double>(cur_fps));",
           "                    limiter->set_target_fps(cur_fps>0?static_cast<double>(cur_fps):default_cap);")
    s=once(s,"                const double target = 1.0 / static_cast<double>(cur_fps);","""
                if (cur_fps<=0) continue;
                const double target = 1.0 / static_cast<double>(cur_fps);""")
    s=once(s,"                if (follow) {","                if (follow && !rate_changed) {")
    return s
