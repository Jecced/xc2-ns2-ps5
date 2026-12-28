// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "nxrt/config.h"
#include "resolution.hpp"
#include "menu_defaults.hpp"
#include "live_settings.hpp"
#include "temporal.hpp"
#include "target.hpp"
namespace xc::ps5 {
inline void apply_defaults(bool native=false) {
    using namespace nxrt;
    // 保留已有配置、环境变量和显式选择的自动模式。
    auto fallback=[](const char* group,const char* key,const char* value) {
        if (!config_has(group,key)) config_set(group,key,value);
    };
    if (native) for (auto item:menu_defaults) fallback(item.section,item.key,item.value);
    fallback("xc2","fps","60");
    select_temporal(int(config_get_int("ps5","temporal_mode",1)),
                    int(config_get_int("ps5","anti_ghost",2)));
    fallback("threads","host_stack_mb","2");
    // 与增强版启动器的 3.0.1 配置保持一致。PS5 继续使用平台内存预算。
    fallback("process","system_resource_size","100663296");
    // 给主机图形、音频与驱动保留空间，避免启动探测吃满全部直接内存。
    fallback("memory","app_memory_mb","8192");
    fallback("title","display_version","3.0.1");
    fallback("ipc","stub_result","0");
    fallback("nvn","quad_split","16");
    fallback("nvn","earlyz_fs","auto");
    fallback("nvn","earlyz_mask","1");
    fallback("nvn","front_face_mode","2");
    // 旧版准备入口保持关闭。主机原包路径统一由 prewarm_boot 控制部件编译和整管线预热。
    fallback("nvn","auto_prepare","false");
    if(native) fallback("nvn","prewarm_boot","true");
    // 上游为防止剧情回放异常使用英式英语。保留显式语言清单和地区设置。
    fallback("title","supported_languages","ja,en-GB,fr,de,it,es,zh-CN,zh-TW,ko,zh-Hans,zh-Hant");
    fallback("system","region","USA");
    fallback("fs","save_backups_recent","5");
    // NVN 在首次送显时缓存设置。非零值允许游戏帧率模块随后动态调整。
    live_settings.default_interval=config_has("nvn","present_interval_hz")?0:30;
    fallback("nvn","present_interval_hz",config_get_int("xc2","fps",60)==60?"60":"30");
    // 独立原包版即使缺安装模板也采用同一套首启参数。已有设置（包括自动分辨率）优先。
    if (native) {
        fallback("fs","require_nup","true");
        fallback("am","operation_mode","docked");
        fallback("am","resolution","1920x1080");
        fallback("gfx","present_mode","fifo");
        fallback("nvn","gpl","false");
        fallback("nvn","async_pipeline_threads","1");
        fallback("nvn","tex_prep_mb","32");
        fallback("media","video_decoder","library");
        fallback("media","movie_timer_poke","1");
        fallback("media","movie_pts_wallclock","0");
    }
    fallback("xc2","native_res",native?"2":"0");
    // 旧版菜单写入的模式 1 会绕过场景合成。仅迁移本端两个旧档位。
    if (config_get_int("xc2","native_res",0)==1) {
        const auto cls=config_get_int("xc2","res_class",0);
        if (cls==1 || cls==2) config_set("xc2","native_res","2");
    }
    if (config_get_int("xc2","native_res",0)==2) {
        auto cls=config_get_int("xc2","res_class",0);
        auto w=config_get_int("xc2","native_w",0), h=config_get_int("xc2","native_h",0);
        // 仅迁移旧菜单写入的固定档，保留自动、原生 4K 和其他自定义尺寸。
        if (w==3200 && h==1800 && cls==1) {
            config_set("xc2","res_class","2");
            config_set("xc2","native_w","2560");
            config_set("xc2","native_h","1440");
            config_set("xc2","dynamic_60","0");
            cls=2; w=2560; h=1440;
        }
        if (!w && !h) w=cls==1?3840:2560;
        for (auto p:resolutions) {
            if (!p.cls || (cls && p.cls!=cls) || (w && w!=p.w) || (h && h!=p.h)) continue;
            fallback("xc2","res_class",p.cls==1?"1":"2");
            if (config_get_int("xc2","res_class",0)!=p.cls) break;
            fallback("xc2","native_w",std::to_string(p.w).c_str());
            fallback("xc2","native_h",std::to_string(p.h).c_str());
            break;
        }
    }
    fallback("gfx","window_width","3840");
    dynamic_resolution.current=resolution_index();
    fallback("gfx","window_height","2160");
    xc::ps5::strength.store(int(std::clamp<int64_t>(config_get_int("ps5","vibration",100),0,100)));
}
}
