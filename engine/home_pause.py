"""在 PS5 主画面暂停游戏逻辑，保留主机线程和驱动的真实时钟。"""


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
    if name == "xc2_frame_rate.cpp":
        s = header + '#include "nxrt/diag.h"\n' + s
        s = once(s, 'void arm_frame_boundary(uint64_t main_base) {', '''
extern "C" int sceSystemServiceGetStatus(void*);
extern "C" void xc3n2_ps5_frame_heartbeat(void);
static bool home_wait() {
    using namespace std::chrono;
    static const bool enabled=nxrt::config_get_bool("ps5","pause_on_home",true);
    static auto next=steady_clock::time_point{};
    if (!enabled || steady_clock::now()<next) return false;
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
        return status.away(rc);
    };
    next=steady_clock::now()+milliseconds(32);
    if (!query()) return false;
    auto now=[] { LARGE_INTEGER t; QueryPerformanceCounter(&t); return uint64_t(t.QuadPart); };
    xc::ps5::home.change(true,now);
    const auto start=steady_clock::now();
    NXLOG_I("xc2.focus","paused at frame boundary");
    do {
        nxrt::diag_progress();
        std::this_thread::sleep_for(milliseconds(32));
    } while (query());
    // 恢复前刷新独立的 GPU 监测计时，避免在第一帧提交之前误报。
    xc3n2_ps5_frame_heartbeat();
    xc::ps5::home.change(false,now);
    xc::ps5::scene_cut();
    if (auto* limiter=nxrt::play::limiter()) limiter->reset_schedule();
    NXLOG_I("xc2.focus","resumed after %lld ms",
        (long long)duration_cast<milliseconds>(steady_clock::now()-start).count());
    return true;
}
void arm_frame_boundary(uint64_t main_base) {''')
        return once(s, '        bool field=false;', '''        if (home_wait()) xc::ps5::boundary={};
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
