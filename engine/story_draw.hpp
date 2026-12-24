// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "home_pause.hpp"
#include "story.hpp"
#include "nxrt/memory.h"
#include "nxrt/log.h"
#include <imgui.h>
#include <chrono>
#include <algorithm>
namespace xc2::game { bool is_event_active(); }

namespace xc::story {
inline Captions captions;
inline uint64_t stamp() {
    using namespace std::chrono;
    return xc::ps5::home.tick([]() -> uint64_t {
        return duration_cast<nanoseconds>(steady_clock::now().time_since_epoch()).count();
    });
}

extern "C" void xc_story_command(uint32_t id) {
    captions.command(id);
    static std::atomic<unsigned> messages{};
    if ((id==0x100 || id==0x101) && messages.fetch_add(1)<40)
        NXLOG_I("xc2.story","command=%x",id);
}
extern "C" uint32_t xc_story_line(uint64_t addr,uint32_t enabled) {
    auto read=[addr](size_t off,char& byte) {
        if (addr<0x10000 || addr>UINT64_MAX-512) return false;
        const uint64_t p=addr+off;
        if ((!off || !(p&4095)) && !nxrt::mem::is_mapped(p,std::min<uint64_t>(4096-(p&4095),512-off)))
            return false;
        byte=*reinterpret_cast<const char*>(p);
        return true;
    };
    const bool accepted=captions.accept(enabled!=0,stamp(),read);
    static std::atomic<unsigned> lines{};
    if (lines.fetch_add(1)<40)
        NXLOG_I("xc2.story","normal enabled=%u resolved=%d overlay=%d",enabled,int(addr!=0),int(accepted));
    return accepted?0u:1u;
}

inline void draw(float w,float h) {
    if (!captions.ready.load()) captions.ready=true;
    if (!captions.live.load()) return;
    Line line;
    if (!captions.snapshot(stamp(),xc2::game::is_event_active(),line)) return;
    auto* font=ImGui::GetFont();
    auto* d=ImGui::GetForegroundDrawList();
    const float size=std::min(w/48.f,h/27.f),wrap=w*.82f;
    const auto box=font->CalcTextSizeA(size,1e6f,wrap,line.text);
    const float x=(w-box.x)*.5f,y=h*.91f-box.y,r=std::max(1.f,size*.048f);
    for (int i=-1;i<=1;++i) for (int j=-1;j<=1;++j)
        if (i || j) d->AddText(font,size,{x+i*r,y+j*r},IM_COL32(0,0,0,216),line.text,nullptr,wrap);
    d->AddText(font,size,{x,y},IM_COL32(255,255,255,255),line.text,nullptr,wrap);
    static unsigned shown{};
    if (shown!=line.serial) {
        shown=line.serial;
        if (shown<=40) NXLOG_I("xc2.story","draw=%u bytes=%u",shown,unsigned(std::strlen(line.text)));
    }
}
}
