// SPDX-License-Identifier: GPL-3.0-or-later
// 对应 nxrecomp/lift/tier2 的向量运算。先复制源寄存器，再写结果，支持目标与源重叠。
#pragma once
#include "nx_float.hpp"
namespace xc::compiler::nx {
inline string vector_math(uint32_t w) {
    const unsigned size=(w>>22)&3,rm=(w>>16)&31;
    const bool q=w&(1u<<30),u=w&(1u<<29);
    auto dst=vec(w&31),src=vec((w>>5)&31);
    auto loop=[](unsigned n){return "; for (int k = 0; k < "+to_string(n)+"; k++) r.";};
    auto finish="; "+dst+" = r; }";
    const auto fixed=w&0xff80fc00;
    if((fixed&0xbfffffff)==0x0f00fc00 || (fixed&0xbfffffff)==0x0f00e400) {
        const unsigned imm=(w>>16)&127;
        if(imm<32 || (imm>=64 && !q)) return {};
        const unsigned bits=imm>=64?64:32;
        auto n=to_string(bits),scale=decimal(std::ldexp(1.0,2*bits-imm));
        auto begin="{ V128 S = "+src+"; V128 r = nx::vzero()"+loop((q?128:64)/bits);
        if(w&4096) return begin+"s"+n+"[k] = nx::fcvt_sat<int"+n+"_t>(std::trunc((S.f"+n+"[k]) * "+scale+"))"+finish;
        string f=bits==32?"float":"double";
        return begin+"f"+n+"[k] = "+f+"("+f+"(S.s"+n+"[k]) / "+f+"("+scale+"))"+finish;
    }
    if((w&0xbfa0fc00)==0x2e20ec00 && (!(size&1) || q)) {
        const unsigned bits=(size&1)?64:32;
        auto n=to_string(bits);
        return "{ V128 S = "+src+", T = "+vec(rm)+"; V128 r = nx::vzero()"+loop((q?128:64)/bits)+
               "u"+n+"[k] = std::fabs(S.f"+n+"[k]) >= std::fabs(T.f"+n+"[k]) ? uint"+n+"_t(~0ull) : 0"+finish;
    }
    const auto key=w&0xbf20fc00;
    const bool halve=(key==0x0e200400 || key==0x0e202400) && size<3;
    const bool element=(w&0xbf00e400)==0x0f00c000;
    if(halve || ((element || (key&0xdfffffff)==0x0e20b400) && (size==1 || size==2))) {
        const unsigned bits=8u<<size;
        auto n=to_string(bits);
        auto m=vec(element && size==1?rm&15:rm);
        auto lane=element?to_string((((w>>11)&1)<<(3-size))|(((w>>20)&3)>>(size-1))):"k";
        auto a="S0.s"+n+"[k]",b="S1.s"+n+"["+lane+"]";
        auto begin="{ V128 S0 = "+src+"; V128 S1 = "+m+"; V128 O = "+dst+"; V128 r = nx::vzero()"+
                   loop((q?128:64)/bits)+"s"+n+"[k] = int"+n+"_t(";
        if(halve) return begin+"(int64_t("+a+") "+((w&8192)?"-":"+")+" int64_t("+b+")) >> 1)"+finish;
        auto product="(__int128)"+a+" * (__int128)"+b;
        if(element?(w&4096)!=0:u)
            product="("+product+") * 2 + ((__int128)1 << "+to_string(bits-1)+")";
        else product+=" * 2";
        return begin+"::v_sat_s(("+product+") >> "+n+", "+to_string(size)+"))"+finish;
    }
    return {};
}
}
