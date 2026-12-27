"""PS5 的显示、声音、手柄和游戏默认选项。"""


def live_controls(s, once, section):
    s = once(s, "    bool f3_was_down = false;", "")
    s = section(s, "        const bool f3 = down(VK_F3)", "        static bool f5_was_down", "")
    s = section(s, "    // Gamepad chords for 3D Navigation", "    // Gamepad chords for on-the-fly", "")
    s = once(s, " | nav_pad_mask | leader_chord.pad_mask", " | leader_chord.pad_mask")
    s = once(s, "    static const bool pad_all =", "    const auto physical=pb;\n    static const bool pad_all =")
    s = '#include "menu_pad.hpp"\n#include <chrono>\n#include <mutex>\n' + s
    s = once(s, "        nxrt::hid::ManualInputSource::poll(out);",
             "        std::lock_guard lock(poll_mutex);\n        nxrt::hid::ManualInputSource::poll(out);")
    s = once(s, "    unsigned shots = 0;", "    std::mutex poll_mutex;\n    xc::ps5::MenuPad menu_pad;\n    unsigned shots = 0;")
    s = once(s, "    uint8_t phys_face = 0;", "    bool pad_read=false;\n    uint8_t phys_face = 0;")
    poll = "            if (!nxrt::platform::gamepad_poll(list[i].id, &raw)) continue;"
    s = once(s, poll, poll + "\n            pad_read=true;")
    s = once(s, "    const uint64_t b_all = kb | pb;", """    const auto routed=menu_pad.poll({btn(kBtnMinus),btn(kBtnPlus),btn(kBtnL),btn(kBtnR),btn(kBtnA),btn(kBtnB)},
        physical,phys_face,std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count(),
        pad_read,menu_blocked);
    if (routed.open) xc::ps5::open_requested.store(true);
    if (routed.navigation) xc::ps5::nav_requests.fetch_add(1);""")
    s = once(s, "nxrt::play::note_external_pad(b_all,", "nxrt::play::note_external_pad(routed.menu,")
    for shoulder in ("lb", "rb"):
        key = f"const bool {shoulder}_held = (pb &"
        s = once(s, key, key.replace("pb", "routed.game"))
    return once(s, "    const uint64_t b = b_all & ~menu_mask;", "    const uint64_t b = (routed.game | kb | (pb & ~physical)) & ~menu_mask;")


def defaults(s, once):
    load = '    config_load_file(ini && *ini ? ini : "nxrt.ini");'
    s = '#include "save_library.hpp"\n#include "storage.hpp"\n#include "native_session.hpp"\n#include <unistd.h>\nextern "C" const char* xc3n2_ps5_writable_root();\n' + s
    return once(s, load, """    const bool native_nup=xc::boot::local_session!=nullptr;
    const std::string data_root=xc3n2_ps5_writable_root();
    const bool unified=native_nup && data_root==xc::storage::app;
    const auto origin=unified ? xc::storage::origin(data_root) : xc::storage::Origin::installed;
    if (origin==xc::storage::Origin::invalid) return false;
    if (unified) {
        if (!config_load_file(xc::storage::config(data_root).c_str())) return false;
    } else config_load_file(ini && *ini ? ini : "nxrt.ini");
    xc::ps5::apply_defaults(native_nup);
    // 独立版会在着色器验证完成后一次设置三条路径。旧静态版继续读取原来的外部缓存。
    if (!native_nup && !config_has("nvn","shader_cache")) {
        const auto shaders=std::string(xc3n2_ps5_writable_root())+"/shader_cache/spirv";
        if (access((shaders+"/results.tsv").c_str(),R_OK)==0)
            config_set("nvn","shader_cache",shaders.c_str());
    }
    // 标题进程的工作目录可能只读，管线缓存与预热索引应落在应用可写目录。
    if (!native_nup) for (auto key : {"pipeline_cache","pipeline_keys"}) {
        auto path=config_get_str("nvn",key,(std::string(key)+".bin").c_str());
        if (!path.empty() && path.front()!='/')
            config_set("nvn",key,(std::string(xc3n2_ps5_writable_root())+"/"+path).c_str());
    }
    const bool migrated=origin==xc::storage::Origin::imported;
    const auto save_path_resolved=xc::storage::save_path(data_root,config_get_str("fs","save_dir",""),migrated);
    config_set("fs","save_dir",save_path_resolved.c_str());
    xc::saves::library.boot(config_get_str("fs","save_dir",""));
""")


def hardware(s, once, section):
    s = '#include "pad_audio.hpp"\n#include <mutex>\n' + s
    s = section(s, "        if (b.visibleRegion.width > a.visibleRegion.width", "            best = i;",
                """        if (xc::ps5::display_rank(b.visibleRegion.width,b.visibleRegion.height,b.refreshRate) >
            xc::ps5::display_rank(a.visibleRegion.width,a.visibleRegion.height,a.refreshRate)) {
""")
    s = once(s, "int32_t g_pad_handle = -1;", """int32_t g_pad_handle = -1;
int32_t pad_user=-1;
std::mutex motor_mu;
xc::ps5::PadAudio audio_motor;
xc::ps5::Rumble motor;
xc::ps5::Motors sent;
bool pad_connected=false;
void reset_pad() {
    audio_motor.close();
    sent={};
    motor={};
}""")
    s = once(s, "g_pad_handle = scePadOpen(uid,", "pad_user=uid; g_pad_handle = scePadOpen(uid,")
    s = once(s, "        Ps5VibrationParam stop", """        std::lock_guard lock(motor_mu);
        pad_connected=false;
        reset_pad();
        Ps5VibrationParam stop""")
    s = once(s, "    *out = GamepadRaw{};", """    {
        std::lock_guard lock(motor_mu);
        if (hw_ok!=pad_connected) { reset_pad(); pad_connected=hw_ok; }
    }
    *out = GamepadRaw{};""")
    s = section(s, "bool gamepad_rumble(uint32_t id,", "int pump_events(bool, int)", """
namespace {
bool apply_motors(uint64_t stamp) {
    if (!pad_connected) return false;
    auto next=motor.value(stamp,xc::ps5::strength.load(),xc::ps5::pulse.exchange(false));
    if (audio_motor.send(pad_user,g_pad_handle,next)) { sent={}; return true; }
    if (next==sent) return true;
    Ps5VibrationParam vp{next.low,next.high};
    if (scePadSetVibration(g_pad_handle,&vp)!=0) return false;
    sent=next;
    return true;
}
}
bool gamepad_rumble(uint32_t id,uint16_t low,uint16_t high,uint32_t duration) {
    if (id>1 || g_pad_handle<0) return false;
    std::lock_guard lock(motor_mu);
    auto stamp=ticks_ns();
    motor.request(stamp,low,high,duration);
    return apply_motors(stamp);
}

""")
    return once(s, "    int pushed = 0;", """    if (g_pad_handle>=0) {
        std::lock_guard lock(motor_mu);
        apply_motors(ticks_ns());
    }
    int pushed = 0;""")
