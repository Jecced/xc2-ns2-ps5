// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "diag165_state.hpp"
#include "nxrt/memory.h"
#include "nxrt/log.h"
#include <cstring>

namespace xc165 {
using Addr=uint64_t;
inline std::atomic<Addr> text_node{},film_node{},letter{},screen{},glyph{},film_draw{};
inline std::atomic<unsigned> limits[5][16]{};
inline bool valid(Addr p,size_t n) {
    return p>=65536 && p<=UINT64_MAX-n && nxrt::mem::is_mapped(p,n);
}
template<class T> T get(Addr p) {
    T t{};
    std::memcpy(&t,reinterpret_cast<const void*>(p),sizeof(t));
    return t;
}
inline void cue_start(unsigned n,int64_t pts) {
    if (!select(n,pts)) return;
    text_node=0; letter=0; glyph=0;
    NXLOG_I("xc2.d165","sample=%u seq=%u pts=%lld",epoch.load(),n,(long long)pts);
}
inline bool live() { return tick.load(std::memory_order_relaxed)<until.load(std::memory_order_relaxed); }
inline void identify(Addr p) {
    if (live() && valid(p,0xd0)) { text_node=p; letter=get<Addr>(p+0xc8); }
}
inline void layout_done(Addr p) {
    if (live() && p==text_node && valid(p,0xd0))
        NXLOG_I("xc2.d165","sample=%u layout layer=%u local=%u flags=%x",epoch.load(),
                unsigned(get<uint16_t>(p+0x5c)),unsigned(get<uint8_t>(p+0x58)),get<uint32_t>(p+0x98));
}
inline void object(unsigned phase_id,unsigned frame,Addr p,const char* tag) {
    auto parent=get<Addr>(p+0x90);
    const int pv=valid(parent,9)?int(get<uint8_t>(parent+8)):-1;
    NXLOG_I("xc2.d165","sample=%u t=%u ui=%s local=%u parent_link=%d layer=%u flags=%x xy=%d,%d size=%ux%u alpha=%.3f",
            phase_id,frame,tag,unsigned(get<uint8_t>(p+0x58)),pv,unsigned(get<uint16_t>(p+0x5c)),
            get<uint32_t>(p+0x98),int(get<int16_t>(p+40)),int(get<int16_t>(p+42)),
            unsigned(get<uint16_t>(p+124)),unsigned(get<uint16_t>(p+126)),double(get<float>(p+0x6c)));
}
// 仅匹配已知控件，未记录地址、台词或任意内存。调用全部位于游戏原有分支内。
extern "C" void xc_probe165(uint32_t stage,Addr p,Addr param) {
    if (stage==1) {
        if (valid(p,0xd0)) { film_node=p; screen=get<Addr>(p+0xc8); film_draw=0; }
        return;
    }
    if (!live() || !p) return;
    const unsigned id=epoch.load(),frame=tick.load();
    auto allow=[&](unsigned k,unsigned count=3) { return limits[id][k].fetch_add(1)<count; };
    if (stage==2) {
        if (p==text_node || p==film_node) {
            const bool movie=p==film_node;
            if (allow(movie?1:0) && valid(p,0xd0)) object(id,frame,p,movie?"video":"subtitle");
        } else if (valid(p,0xc0)) {
            auto name=reinterpret_cast<const char*>(p+0xa0);
            if (!std::strncmp(name,"TXT_pause",10) && allow(2)) object(id,frame,p,"pause");
            if (!std::strncmp(name,"LAY_challenge",13) && allow(3)) object(id,frame,p,"qte");
        }
    } else if (stage==3 || stage==4) {
        if (p==letter && allow(stage+1))
            NXLOG_I("xc2.d165","sample=%u t=%u resource=%s ok=%d",id,frame,stage==3?"create":"activate",int(param!=0));
    } else if (stage==5 || stage==6) {
        const bool movie=stage==6;
        if (p!=(movie?screen:letter).load() || !valid(p,0x438)) return;
        const Addr resource=get<Addr>(p+0x430);
        const Addr draw=movie?p+0x438:(valid(resource,64)?get<Addr>(resource+56):0);
        (movie?film_draw:glyph)=draw;
        auto flags=get<uint32_t>(p+0xe0);
        if (allow(movie?7:6,10))
            NXLOG_I("xc2.d165","sample=%u t=%u test=%s active=%d draw=%d flags=%x blocked=%d alt=%d gates=%.4f,%.4f,%.4f,%.4f",
                    id,frame,movie?"video":"subtitle",int(movie||resource),int(draw!=0),flags,
                    int((flags&0x90000)!=0),int((param&1) && (flags&0x400)),double(get<float>(p+808)),
                    double(get<float>(p+812)),double(get<float>(p+816)),double(get<float>(p+820)));
    } else if (stage>=7 && stage<=9) {
        const bool movie=p==film_draw;
        if (!movie && p!=glyph) return;
        if (allow(8+2*(stage-7)+unsigned(movie),14))
            NXLOG_I("xc2.d165","sample=%u t=%u %s=%s bucket=%u",id,frame,
                    stage==7?"enqueue":stage==8?"alternate":"execute",movie?"video":"subtitle",unsigned(param));
    }
}
}
