// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "nxrt/log.h"
#include "nxrt/memory.h"
#include "scene.hpp"
#include <cstring>

namespace xc::ps5 {
// 仅在游戏字幕控件同步调用原生排版器期间允许回退。日志不保留文字和游戏指针。
extern "C" uint32_t xc_native_caption(uint32_t stage,uint64_t value) {
    static thread_local bool attaching=false;
    static thread_local unsigned serial=0,slot=0,style=0;
    switch(stage) {
    case 0:
        if (value==0x100) {
            ++serial;
            NXLOG_I("xc2.caption","seq=%u message=show event=%d",serial,int(in_event.load()));
        } else if (value==0x101 || value==0x45 || value==2) {
            NXLOG_I("xc2.caption","seq=%u clear=%x",serial,unsigned(value));
        }
        break;
    case 1:
        if (!value) NXLOG_I("xc2.caption","seq=%u option=off",serial);
        break;
    case 2:
        if (value&1) NXLOG_I("xc2.caption","seq=%u script=undisp",serial);
        break;
    case 3:
        slot=unsigned(value);
        style=0;
        attaching=true;
        break;
    case 4:
        attaching=false;
        NXLOG_I("xc2.caption","seq=%u slot=%u layout=%u",serial,slot,style);
        break;
    case 5:
        if (attaching) style=2;
        return attaching;
    case 6:
        if (attaching && value>=0x10000 && value<=UINT64_MAX-128 &&
            nxrt::mem::is_mapped(value,128)) {
            if (!style) style=1;
            auto p=reinterpret_cast<const uint8_t*>(value);
            uint16_t w,h;
            std::memcpy(&w,p+0x7c,2);
            std::memcpy(&h,p+0x7e,2);
            NXLOG_I("xc2.caption","seq=%u visible=%d bounds=%ux%u",serial,int(p[0x58]&1),unsigned(w),unsigned(h));
        }
        break;
    }
    return 0;
}
}
