// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "nxrt/log.h"
#include "nxrt/memory.h"
#include "scene.hpp"
#include "cue_sync.hpp"
#include <cstring>
#ifdef XC_DIAG165
#include "diag165_guest.hpp"
#endif

namespace nxrt::media { int64_t media_film_video_pts(); }
namespace xc::ps5 {
static thread_local CueSync cue;
// 记录播放游标首次推进以及最近一次交付的画面时间戳，不把解码预载当作播放。
extern "C" uint32_t xc_voice_edge(uint32_t stage,uint64_t value,uint32_t arg) {
    switch(stage) {
    case 0: cue.begin(in_event.load() && !ui_paused.load()); break;
    case 1: cue.play(value); break;
    case 2: {
        const bool voice=cue.started;
        const bool due=cue.ready(uint32_t(value),arg);
        if (voice) NXLOG_I("xc2.caption","voice=start due=%d video_pts=%lld",
                          int(due),static_cast<long long>(nxrt::media::media_film_video_pts()));
        return due;
    }
    case 3: return value>=0x10000 && value<=UINT64_MAX-arg && nxrt::mem::is_mapped(value,arg);
    case 4: cue.submit(); break;
    case 5: return cue.finish();
    }
    return 0;
}
extern "C" void xc_voice_cursor(float last,float now) {
    if (last<=0 && now>0 && in_event.load())
        NXLOG_I("xc2.caption","voice=progress cursor=%.4f video_pts=%lld",
                double(now),static_cast<long long>(nxrt::media::media_film_video_pts()));
}
// 仅在游戏字幕控件同步调用原生排版器期间允许回退。日志不保留文字和游戏指针。
extern "C" uint32_t xc_native_caption(uint32_t stage,uint64_t value) {
    static thread_local bool attaching=false;
    static thread_local unsigned serial=0,slot=0,style=0;
    switch(stage) {
    case 0:
        if (value==0x100) {
            ++serial;
            NXLOG_I("xc2.caption","seq=%u message=show event=%d video_pts=%lld",serial,int(in_event.load()),
                    static_cast<long long>(nxrt::media::media_film_video_pts()));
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
#ifdef XC_DIAG165
        xc165::cue_start(serial,nxrt::media::media_film_video_pts());
#endif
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
#ifdef XC_DIAG165
            xc165::layout_done(value);
#endif
            if (!style) style=1;
            auto p=reinterpret_cast<const uint8_t*>(value);
            uint16_t w,h;
            std::memcpy(&w,p+0x7c,2);
            std::memcpy(&h,p+0x7e,2);
            NXLOG_I("xc2.caption","seq=%u visible=%d bounds=%ux%u",serial,int(p[0x58]&1),unsigned(w),unsigned(h));
        }
        break;
#ifdef XC_DIAG165
    case 8:
        if (attaching) xc165::identify(value);
        break;
#endif
    case 7:
        cue.note_post();
        if (in_event.load()) NXLOG_I("xc2.caption","post=show same_tick=%d",int(cue.sending));
        break;
    }
    return 0;
}
}
