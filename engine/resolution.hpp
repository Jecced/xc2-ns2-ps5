// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <string>

namespace xc::ps5 {
// 1800p 与原生 4K 共用 4K 基准尺寸，前者只缩小场景渲染目标。
struct Resolution { int cls,w,h; };
inline constexpr Resolution resolutions[]={{2,2560,1440},{1,3200,1800},{1,3840,2160},{0,0,0}};
inline constexpr int automatic=3,dynamic_60=4;
inline int resolution_index() {
    using namespace nxrt;
    if (config_get_int("xc2","native_res",0)!=2) return automatic;
    auto cls=config_get_int("xc2","res_class",0);
    auto w=config_get_int("xc2","native_w",0), h=config_get_int("xc2","native_h",0);
    for (int i=0;i<automatic;++i) {
        auto p=resolutions[i];
        if (p.cls==cls && p.w==w && p.h==h)
            return i==0 && config_get_int("xc2","dynamic_60",0)==1 ? dynamic_60 : i;
    }
    return automatic;
}
inline bool save_resolution(int index) {
    if (index<0 || index>dynamic_60) return false;
    auto p=resolutions[index==dynamic_60?0:index];
    return nxrt::config_write_keys("xc2",{
        {"native_res",p.cls?"2":"0"},{"res_class",std::to_string(p.cls)},
        {"native_w",std::to_string(p.w)},{"native_h",std::to_string(p.h)},
        {"dynamic_60",index==dynamic_60?"1":"0"}});
}
}
