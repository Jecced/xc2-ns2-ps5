"""PS5 的显示、声音、手柄和游戏默认选项。"""


def defaults(s, once):
    load = '    config_load_file(ini && *ini ? ini : "nxrt.ini");'
    s = 'extern "C" const char* xc3n2_ps5_writable_root();\n' + s
    return once(s, load, load + """
    xc::ps5::apply_defaults();
    if (config_get_str("fs","save_dir","").empty())
        config_set("fs","save_dir",(std::string(xc3n2_ps5_writable_root())+"/save").c_str());
""")


def hardware(s, once, section):
    s = '#include "target.hpp"\n#include <mutex>\n' + s
    s = section(s, "        if (b.visibleRegion.width > a.visibleRegion.width", "            best = i;",
                """        if (xc::ps5::display_rank(b.visibleRegion.width,b.visibleRegion.height,b.refreshRate) >
            xc::ps5::display_rank(a.visibleRegion.width,a.visibleRegion.height,a.refreshRate)) {
""")
    s = section(s, "bool gamepad_rumble(uint32_t id,", "int pump_events(bool, int)", """
namespace {
std::mutex motor_mu;
xc::ps5::Rumble motor;
xc::ps5::Motors sent;
bool apply_motors(uint64_t stamp) {
    auto next=motor.value(stamp,xc::ps5::strength.load(),xc::ps5::pulse.exchange(false));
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
