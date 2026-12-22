// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "nxrt/config.h"
#include "target.hpp"
namespace xc::ps5 {
inline void apply_defaults() {
    using namespace nxrt;
    // 保留已有配置、环境变量和显式选择的自动模式。
    auto fallback=[](const char* group,const char* key,const char* value) {
        if (!config_has(group,key)) config_set(group,key,value);
    };
    fallback("xc2","fps","60");
    fallback("xc2","native_res","1");
    fallback("xc2","native_w","2560");
    fallback("xc2","native_h","1440");
    fallback("gfx","window_width","3840");
    fallback("gfx","window_height","2160");
    xc::ps5::strength.store(int(std::clamp<int64_t>(config_get_int("ps5","vibration",100),0,100)));
}
}
