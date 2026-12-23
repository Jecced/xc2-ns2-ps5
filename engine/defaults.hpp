// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "nxrt/config.h"
#include "target.hpp"
namespace xc::ps5 {
// 自动沿用游戏的动态分辨率。固定尺寸保留时域合成，避免仅显示界面。
inline int resolution_index() {
    using namespace nxrt;
    if (config_get_int("xc2","native_res",0)!=2) return 2;
    auto cls=config_get_int("xc2","res_class",0);
    return cls==2 ? 0 : cls==1 ? 1 : 2;
}
inline bool save_resolution(int index) {
    if (index<0 || index>2) return false;
    return nxrt::config_write_keys("xc2",{
        {"native_res",index==2?"0":"2"},
        {"res_class",index==2?"0":index==1?"1":"2"},
        {"native_w",index==2?"0":index==1?"3840":"2560"},
        {"native_h",index==2?"0":index==1?"2160":"1440"}});
}
inline void apply_defaults() {
    using namespace nxrt;
    // 保留已有配置、环境变量和显式选择的自动模式。
    auto fallback=[](const char* group,const char* key,const char* value) {
        if (!config_has(group,key)) config_set(group,key,value);
    };
    fallback("xc2","fps","60");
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
    // 自动全量编译独立于 gpl。首屏优先，仍然加载着色器包并预热已记录的管线。
    fallback("nvn","auto_prepare","false");
    // 上游为防止剧情回放异常使用英式英语。保留显式语言清单和地区设置。
    fallback("title","supported_languages","ja,en-GB,fr,de,it,es,zh-CN,zh-TW,ko,zh-Hans,zh-Hant");
    fallback("system","region","USA");
    fallback("fs","save_backups_recent","5");
    // NVN 在首次送显时缓存设置。非零值允许游戏帧率模块随后动态调整。
    fallback("nvn","present_interval_hz",config_get_int("xc2","fps",60)==60?"60":"30");
    fallback("xc2","native_res","0");
    // 旧版菜单写入的模式 1 会绕过场景合成。仅迁移本端两个旧档位。
    if (config_get_int("xc2","native_res",0)==1) {
        const auto cls=config_get_int("xc2","res_class",0);
        if (cls==1 || cls==2) config_set("xc2","native_res","2");
    }
    if (config_get_int("xc2","native_res",0)==2) {
        if (!config_has("xc2","res_class")) {
            auto w=config_get_int("xc2","native_w",2560);
            auto h=config_get_int("xc2","native_h",w==3840?2160:1440);
            if (w==3840 && h==2160) config_set("xc2","res_class","1");
            if (w==2560 && h==1440) config_set("xc2","res_class","2");
        }
        int preset=resolution_index();
        if (preset!=2) {
            fallback("xc2","native_w",preset?"3840":"2560");
            fallback("xc2","native_h",preset?"2160":"1440");
        }
    }
    fallback("gfx","window_width","3840");
    fallback("gfx","window_height","2160");
    xc::ps5::strength.store(int(std::clamp<int64_t>(config_get_int("ps5","vibration",100),0,100)));
}
}
