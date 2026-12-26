// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

namespace xc::ps5 {
// 按设置页可修改的范围列出。游戏包、存档、缓存、外部模组和测试路径不在此表内。
struct MenuDefault {
    const char* section;
    const char* key;
    const char* value;
};
inline constexpr MenuDefault menu_defaults[]={
    {"xc2","fps","60"},
    {"xc2","nav_overlay","false"},
    {"xc2","nav_mode","1"},
    {"xc2","party_switch","false"},
    {"xc2","dual_aegis","false"},
    {"system","language","auto"},
    {"nvn","present_ahead","1"},
    {"nvn","acquire_wait","true"},
    {"nvn","snapshot_instances","true"},
    {"nvn","prewarm_boot","true"},
    {"ps5","fps_hud_pos","0"},
    {"ps5","compact_hud","true"},
    {"ps5","show_frametime","true"},
    {"ps5","debug_log","true"},
    {"ps5","detailed_log","false"},
    {"ps5","temporal_mode","1"},
    {"ps5","anti_ghost","2"},
    {"ps5","vibration","100"},
    {"ps5","button_layout","2"},
    {"ps5","framegen","0"},
    {"ps5","adaptive","true"},
    {"ps5","low_latency","true"},
    {"ps5","split_hud","true"},
    {"ps5","landmark_hint","false"},
    {"ps5","nav_banner","false"},
    {"upscale","mode","fsr1"},
    {"upscale","sharpness","0.8"},
    {"audio","volume","1.0"}
};
// 宽高依赖分辨率档位。旧配置的空缺值由分辨率迁移逻辑推断，不能逐项套用 1440p。
inline constexpr MenuDefault display_defaults[]={
    {"gfx","window_width","3840"},
    {"gfx","window_height","2160"},
    {"xc2","native_res","2"},
    {"xc2","res_class","2"},
    {"xc2","native_w","2560"},
    {"xc2","native_h","1440"}
};
}
