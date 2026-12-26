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
    const auto narrow=w&0xbf3ffc00;
    const bool sat=narrow==0x0e214800 || narrow==0x2e212800;
    const unsigned imm=(w>>16)&127;
    const bool shift=(w&0xbf80f400)==0x0f008400;
    if((sat && size<3) || (shift && imm>=8 && imm<64)) {
        const unsigned bits=8u<<(sat?size:std::bit_width(imm)-4),count=64/bits;
        auto n=to_string(bits),wide=to_string(bits*2);
        const bool sign=sat && !u;
        auto type=(sign?"int":"uint")+n+"_t";
        auto begin="{ V128 S = "+src+"; V128 r = "+(q?dst:"nx::vzero()")+loop(count)+
                   (sign?"s":"u")+n+"["+to_string(q?count:0)+" + k] = "+type+"(";
        if(sat) return begin+"nx::sat<"+type+">(int64_t(S.s"+wide+"[k])))"+finish;
        auto src64="uint64_t(S.u"+wide+"[k])",amount=to_string(bits*2-imm);
        auto expr=src64+" >> "+amount;
        if(w&2048) expr="(("+expr+") + (("+src64+" >> ("+amount+" - 1)) & 1))";
        return begin+expr+")"+finish;
    }
    const auto fixed=w&0xff80fc00;
    if((fixed&0xbfffffff)==0x0f00fc00 || (fixed&0xbfffffff)==0x0f00e400) {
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
    if(narrow==0x2e200800 && size<=1) {
        auto n=to_string(8u<<size),group=to_string(4>>size);
        return "{ V128 S = "+src+"; V128 r = nx::vzero()"+loop((q?16:8)>>size)+"u"+n+
               "[k] = S.u"+n+"[(k / "+group+") * "+group+" + ("+group+" - 1 - k % "+group+")]"+finish;
    }
    if(narrow==0x0e20a800 && (size<3 || q)) {
        auto n=to_string(8u<<size);
        return "{ V128 S = "+src+"; V128 T = "+src+"; V128 r = nx::vzero()"+loop((q?16:8)>>size)+
               "u"+n+"[k] = (S.s"+n+"[k] < 0) ? uint"+n+"_t(~0ull) : 0"+finish;
    }
    if(narrow==0x2e30a800 && (size<2 || (q && size==2))) {
        auto n=to_string(8u<<size),a=src+".u"+n+"[k]";
        return "{ uint"+n+"_t s_ = 0; for (int k = 0; k < "+to_string((q?16:8)>>size)+
               "; k++) s_ = "+a+" > s_ ? "+a+" : s_; V128 r = nx::vzero(); r.u"+n+"[0] = s_"+finish;
    }
    auto binary=[&](unsigned lanes) {
        return "{ V128 S0 = "+src+"; V128 S1 = "+vec(rm)+"; V128 O = "+dst+"; V128 r = nx::vzero()"+loop(lanes);
    };
    auto distance=[](const string& a,const string& b) {
        return a+" > "+b+" ? uint64_t("+a+") - uint64_t("+b+") : uint64_t("+b+") - uint64_t("+a+")";
    };
    if(!q && size<3 && (key==0x2e200000 || key==0x2e201000 || key==0x2e202000 || key==0x2e207000)) {
        auto n=to_string(8u<<size),wide=to_string(16u<<size);
        auto a="uint64_t(S0.u"+(key==0x2e201000?wide:n)+"[k])",b="uint64_t(S1.u"+n+"[k])";
        auto expr=key==0x2e207000?distance(a,b):a+(key==0x2e202000?" - ":" + ")+b;
        return binary(8>>size)+"u"+wide+"[k] = uint"+wide+"_t("+expr+")"+finish;
    }
    auto op=key&0xdfffffff;
    if((size<3 && (op==0x0e206400 || op==0x0e206c00 || key==0x2e207400)) ||
       ((size<3 || q) && op==0x0e204400)) {
        auto n=to_string(8u<<size),lane=(u?"u":"s")+n+"[k]",type=(u?"uint":"int")+n+"_t";
        auto a="S0."+lane,b="S1."+lane;
        string expr;
        if(op==0x0e204400) {
            auto shift="int8_t(S1.u"+n+"[k])",value=(u?"uint64_t(":"int64_t(")+a+")";
            auto high=u?"0":"("+a+" < 0 ? -1 : 0)";
            expr=shift+" >= 0 ? ("+shift+" >= "+n+" ? 0 : "+value+" << "+shift+") : ("+
                 shift+" <= -"+n+" ? "+high+" : "+value+" >> -"+shift+")";
        } else if(key==0x2e207400) expr=distance(a,b);
        else expr=a+(op==0x0e206400?" > ":" < ")+b+" ? "+a+" : "+b;
        return binary((q?16:8)>>size)+lane+" = "+type+"("+expr+")"+finish;
    }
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
