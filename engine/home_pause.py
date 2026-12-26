"""在 PS5 主画面和触摸板设置页暂停游戏逻辑，保留主机线程和驱动的真实时钟。"""


def apply(path, s, once):
    name = path.name
    header = '#include "home_pause.hpp"\n'
    if name == "xc3n2_stubs_ps5.cpp":
        return header + once(s, 'if (now_ns > last_ns && (now_ns - last_ns) > 6000000000ULL) {',
            '''if (xc::ps5::home.stalled(last_ns,now_ns) &&
                !xc::ps5::flight.waiting_for_game(last_ns,now_ns) &&
                last_ns==g_ps5_last_frame_ns.load()) {''')
    if name == "gauge.cpp" and path.parent.name == "diag":
        # 卡顿统计只使用前台时间。真实系统时钟与退出监控继续工作。
        s = header + once(s, '''    LARGE_INTEGER v;
    QueryPerformanceCounter(&v);
    return (uint64_t)v.QuadPart;''', '''    return xc::ps5::home.tick([] {
        LARGE_INTEGER v;
        QueryPerformanceCounter(&v);
        return uint64_t(v.QuadPart);
    });''')
        return once(s, '            } else if (seen_frames) {',
                    '            } else if (seen_frames && !xc::ps5::home.paused.load()) {')
    if name == "play.cpp" and path.parent.name=="play":
        # 暂停中不能等来宾的键盘服务。沿用同一手柄映射和按键吞吐，勿再造一条虚拟输入路径。
        return header + once(s, "void frame_boundary_tick() {", """
bool settings_visible() {
    const auto& st=g();
    return st.started && st.overlay && st.overlay->visible();
}
void pump_settings() {
    auto& st=g();
    if (!settings_visible()) return;
    platform::pump_events();
    if (st.window && st.quit_on_close && platform::quit_requested()) quit_now("exit requested");
    input::Event data[64];
    const uint64_t stamp=now_ns();
    while (const size_t count=input::queue_drain(data,64))
        for (size_t i=0;i<count;++i) handle_event(data[i],stamp);
    if (st.overlay->keyboard_open()) return;
    if (auto source=hid::input_source()) {
        hid::InputSnapshot snapshot{};
        source->poll(snapshot);
    }
    if (st.ext_pad_active.load(std::memory_order_acquire)) {
        const auto mask=st.overlay->set_menu_pad(st.ext_pad_buttons.load(),st.ext_pad_lx.load(),st.ext_pad_ly.load());
        st.ext_menu_mask.store(mask,std::memory_order_relaxed);
    }
    if (settings_visible()) nvn::present_last_frame_again();
}

void frame_boundary_tick() {""")
    if name == "nvn_present.cpp":
        # 重绘设置需要渲染队列，不得推进剧情、重复计入游戏帧或消耗游戏限帧时序。
        s = header + once(s, '    { NXFT("present.movie_tick"); media::movie_tick(); }',
                 '''    const bool frozen=xc::ps5::home.paused.load();
    if (!frozen) { NXFT("present.movie_tick"); media::movie_tick(); }''')
        s = once(s, '    extras::pace_note_present();', '    if (!again || !frozen) extras::pace_note_present();')
        return once(s, '    if (FrameLimiter* lim = limiter()) {',
                    '    if (FrameLimiter* lim = limiter(); lim && (!again || !frozen)) {')
    if name == "xc2_frame_rate.cpp":
        s = header + '''#include "nxrt/diag.h"
#include "nxrt/nvn_backend.h"
#include "nxrt/platform.h"
namespace nxrt::play { bool settings_visible(); void pump_settings(); }
''' + s
        s = once(s, 'void arm_frame_boundary(uint64_t main_base) {', '''
extern "C" int sceSystemServiceGetStatus(void*);
extern "C" void xc3n2_ps5_frame_heartbeat(void);
static bool home_wait() {
    using namespace std::chrono;
    using xc::ps5::PauseReason;
    static const bool enabled=nxrt::config_get_bool("ps5","pause_on_home",true);
    static auto next=steady_clock::time_point{};
    auto query=[] {
        xc::ps5::ShellStatus status{};
        int rc=sceSystemServiceGetStatus(&status);
        static int previous=-1;
        const int flags=rc==0 ? int(status.overlay)+256*int(status.background) : -2;
        if (previous!=flags) {
            NXLOG_I("xc2.focus","status=%d overlay=%u background=%u",rc,
                unsigned(status.overlay),unsigned(status.background));
            previous=flags;
        }
        next=steady_clock::now()+milliseconds(32);
        return status.away(rc);
    };
    bool menu=nxrt::play::settings_visible();
    if (!menu && (!enabled || steady_clock::now()<next)) return false;
    bool away=query();
    auto reason=xc::ps5::pause_reason(menu,away,enabled);
    if (reason==PauseReason::playing) return false;
    auto now=[] { LARGE_INTEGER t; QueryPerformanceCounter(&t); return uint64_t(t.QuadPart); };
    auto& clock=xc::ps5::home;
    clock.change(true,now);
    const auto start=steady_clock::now();
    const auto frozen=clock.tick(now);
    const auto before=nxrt::play::frame_clock().frames;
    const auto shown=nxrt::nvn::backend_stats().presents;
    const auto drawn=xc::ps5::menu_draws.load(), pages=xc::ps5::menu_changes.load();
    NXLOG_I("xc2.focus","paused at frame boundary reason=%s",
            reason==PauseReason::settings?"settings":"desktop");
    // 暂停期间不再推送性能日志，必须在进入暂停循环前写出最后一条状态。
    nxrt::log_flush();
    (void)nxrt::platform::gamepad_rumble(1,0,0,1);
    bool background=false;
    do {
        nxrt::diag_progress();
        if (reason==PauseReason::settings) nxrt::play::pump_settings();
        else background=true;
        std::this_thread::sleep_for(milliseconds(reason==PauseReason::settings?16:32));
        const auto visible=nxrt::play::settings_visible();
        if (visible!=menu || steady_clock::now()>=next) away=query();
        menu=visible;
        reason=xc::ps5::pause_reason(menu,away,enabled);
    } while (reason!=PauseReason::playing);
    // 设置与桌面之间切换只冻结一次。恢复时清掉补帧历史、限速预算和监测间隔。
    const auto ticks=clock.tick(now)-frozen;
    const auto frames=nxrt::play::frame_clock().frames-before;
    const auto submitted=nxrt::nvn::backend_stats().presents-shown;
    xc3n2_ps5_frame_heartbeat();
    clock.change(false,now);
    xc::ps5::scene_cut();
    if (auto* limiter=nxrt::play::limiter()) limiter->reset_schedule();
    NXLOG_I("xc2.focus","resumed after %lld ms ticks=%llu game_frames=%llu presents=%llu menu_draws=%llu page_changes=%llu desktop=%d",
        (long long)duration_cast<milliseconds>(steady_clock::now()-start).count(),
        (unsigned long long)ticks,(unsigned long long)frames,(unsigned long long)submitted,
        (unsigned long long)(xc::ps5::menu_draws.load()-drawn),
        (unsigned long long)(xc::ps5::menu_changes.load()-pages),int(background));
    nxrt::log_flush();
    return true;
}
void arm_frame_boundary(uint64_t main_base) {''')
        # 老配置可关掉限帧交接，但不能借此关掉设置暂停。
        s = once(s, '    if (!nxrt::config_get_bool("xc2", "frame_boundary", true)) return;',
                    '    static const bool pace_game=nxrt::config_get_bool("xc2", "frame_boundary", true);')
        return once(s, '        bool field=false;', '''        if (home_wait()) {
            xc::ps5::boundary={};
            xc::ps5::motion_clock.reset();
            xc::ps5::motion_plan.reset();
            xc::ps5::planned_span=0;
            xc::ps5::motion_period=0;
        }
        if (!pace_game) return 0;
        bool field=false;''')
    if name == "time.cpp" and path.parent.name == "kernel":
        return header + once(s, '''    LARGE_INTEGER c;
    QueryPerformanceCounter(&c);
    const uint64_t v = static_cast<uint64_t>(c.QuadPart);''', '''    const uint64_t v=xc::ps5::home.tick([] {
        LARGE_INTEGER c;
        QueryPerformanceCounter(&c);
        return static_cast<uint64_t>(c.QuadPart);
    });''')
    if name == "xc3n2_platform_ps5.cpp":
        return header + once(s, 'bool focused() { return true; }',
                             'bool focused() { return !xc::ps5::home.paused.load(); }')
    if name == "xc3n2_audio_ps5.cpp":
        return header + once(s, '            int32_t rc = sceAudioOutOutput(sce_handle_, grain);', '''
            if (xc::ps5::home.paused.load()) std::memset(grain,0,sizeof(grains[0]));
            int32_t rc = sceAudioOutOutput(sce_handle_, grain);''')
    if name == "audio_out.cpp" and path.parent.name == "services":
        return header + once(s, '    while (started_) {', '''    while (started_) {
        if (xc::ps5::home.paused.load()) {
            cv_.wait_for(lk,std::chrono::milliseconds(12));
            clock_at=dev_moved=Clock::now();
            continue;
        }''')
    if name in ("video_codec.cpp", "movie_adec.cpp"):
        s = header + s
        for fn in (("acquire_output", "release_output") if name == "video_codec.cpp" else ("adec_acquire",)):
            anchor = 'void ' + fn + '(::Ctx* c) {'
            s = once(s, anchor, anchor + '\n    xc::ps5::home.wait_media();')
        if name == "video_codec.cpp":
            s = once(s,'        if (d.stop) return;\n        {\n            static std::atomic<uint32_t> n{0};',
                     '''        if (d.stop) return;
        if (xc::ps5::home.paused.load()) {
            d.cv.wait_for(lk,std::chrono::milliseconds(12));
            continue;
        }
        {
            static std::atomic<uint32_t> n{0};''')
    return s
