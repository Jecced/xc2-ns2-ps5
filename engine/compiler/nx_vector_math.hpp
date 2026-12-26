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
    const bool sat=narrow==0x0e214800 || narrow==0x2e212800 || narrow==0x2e214800;
    const unsigned imm=(w>>16)&127;
    const bool shift=(w&0xbf80f400)==0x0f008400;
    if((sat && size<3) || (shift && imm>=8 && imm<64)) {
        const unsigned bits=8u<<(sat?size:std::bit_width(imm)-4),count=64/bits;
        auto n=to_string(bits),wide=to_string(bits*2);
        const bool sign=sat && !u;
        auto type=(sign?"int":"uint")+n+"_t";
        auto begin="{ V128 S = "+src+"; V128 r = "+(q?dst:"nx::vzero()")+loop(count)+
                   (sign?"s":"u")+n+"["+to_string(q?count:0)+" + k] = "+type+"(";
        if(narrow==0x2e214800) {
            auto a="uint64_t(S.u"+wide+"[k])",max=type+"(~0ull)";
            return begin+a+" > "+max+" ? "+max+" : "+a+")"+finish;
        }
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
    if((narrow==0x2e200800 && size<=1) || (narrow==0x0e201800 && !size)) {
        auto n=to_string(8u<<size),group=to_string(u?4>>size:2);
        return "{ V128 S = "+src+"; V128 r = nx::vzero()"+loop((q?16:8)>>size)+"u"+n+
               "[k] = S.u"+n+"[(k / "+group+") * "+group+" + ("+group+" - 1 - k % "+group+")]"+finish;
    }
    if((narrow==0x0e20a800 || narrow==0x2e209800 || narrow==0x2e208800) && (size<3 || q)) {
        auto n=to_string(8u<<size);
        const char* relation=!u?"<":narrow==0x2e209800?"<=":">=";
        return "{ V128 S = "+src+"; V128 T = "+src+"; V128 r = nx::vzero()"+loop((q?16:8)>>size)+
               "u"+n+"[k] = (S.s"+n+"[k] "+relation+" 0) ? uint"+n+"_t(~0ull) : 0"+finish;
    }
    if(narrow==0x2e30a800 && (size<2 || (q && size==2))) {
        auto n=to_string(8u<<size),a=src+".u"+n+"[k]";
        return "{ uint"+n+"_t s_ = 0; for (int k = 0; k < "+to_string((q?16:8)>>size)+
               "; k++) s_ = "+a+" > s_ ? "+a+" : s_; V128 r = nx::vzero(); r.u"+n+"[0] = s_"+finish;
    }
    if((narrow==0x2e31a800 || narrow==0x0e30a800) && (size<2 || (q && size==2))) {
        auto n=to_string(8u<<size),member=(u?"u":"s")+n,a=src+"."+member;
        return "{ "+(u?string("uint"):string("int"))+n+"_t s_ = "+a+"[0]; for (int k = 1; k < "+
               to_string((q?16:8)>>size)+"; k++) s_ = "+a+"[k] "+(u?"<":">")+" s_ ? "+a+
               "[k] : s_; V128 r = nx::vzero(); r."+member+"[0] = s_"+finish;
    }
    if(narrow==0x2e204800 && size<3) {
        auto n=to_string(8u<<size),type="uint"+n+"_t";
        return "{ V128 S = "+src+"; V128 r = nx::vzero()"+loop((q?16:8)>>size)+"u"+n+"[k] = "+
               type+"(std::countl_zero("+type+"(S.u"+n+"[k])))"+finish;
    }
    if(narrow==0x2e303800 && (size<2 || (q && size==2))) {
        auto n=to_string(8u<<size),wide=to_string(16u<<size);
        return "{ uint64_t s_ = 0; for (int k = 0; k < "+to_string((q?16:8)>>size)+
               "; k++) s_ += "+src+".u"+n+"[k]; V128 r = nx::vzero(); r.u"+wide+"[0] = uint"+wide+"_t(s_)"+finish;
    }
    if(narrow==0x0e217800 && size<2) {
        auto i=q?"k + "+to_string(4>>size):"k";
        return "{ V128 S = "+src+"; V128 r = nx::vzero()"+loop(4>>size)+
               (size?"f64[k] = double(S.f32[":"f32[k] = nx::f16_to_f32(S.u16[")+i+"])"+finish;
    }
    if(narrow==0x0e21c800 && (!size || (size==1 && q))) {
        auto n=to_string(32u<<size);
        return "{ V128 S = "+src+"; V128 r = nx::vzero()"+loop((q?4:2)>>size)+"s"+n+
               "[k] = nx::fcvt_sat<int"+n+"_t>(nx::round_away(S.f"+n+"[k]))"+finish;
    }
    if((w&0xbffffc00)==0x2ef8f800)
        return "{ V128 S = "+src+"; V128 r = nx::vzero()"+loop(q?8:4)+"u16[k] = uint16_t(S.u16[k] ^ 0x8000u)"+finish;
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
    if(narrow==0x2e213800 && size<3) {
        auto n=to_string(8u<<size),wide=to_string(16u<<size),i=q?"k + "+to_string(8>>size):"k";
        return "{ V128 S0 = "+src+"; V128 O = "+dst+"; V128 r = nx::vzero()"+loop(8>>size)+
               "u"+wide+"[k] = uint"+wide+"_t(uint64_t(S0.u"+n+"["+i+"]) << "+n+")"+finish;
    }
    if((narrow==0x0e202800 || narrow==0x0e206800 || narrow==0x2e206800) && size<3) {
        auto n=to_string(8u<<size),wide=to_string(16u<<size);
        auto lane=(u?"u":"s")+wide+"[k]",type=(u?"uint":"int")+wide+"_t";
        auto a=string("S.")+(u?"u":"s")+n+"[2 * k]",b=string("S.")+(u?"u":"s")+n+"[2 * k + 1]";
        bool add=narrow!=0x0e202800;
        auto expr=add?"uint64_t(r."+lane+") + uint64_t("+a+") + uint64_t("+b+")":"int64_t("+a+") + "+b;
        return "{ V128 S = "+src+"; V128 r = "+(add?dst:"nx::vzero()")+loop((q?8:4)>>size)+lane+
               " = "+type+"("+expr+")"+finish;
    }
    if((key==0x0e202000 || key==0x0e201000) && size<3) {
        auto n=to_string(8u<<size),wide=to_string(16u<<size),i=q?"k + "+to_string(8>>size):"k";
        const bool add=key==0x0e201000;
        auto a=add?"S0.s"+wide+"[k]":"S0.s"+n+"["+i+"]";
        return binary(8>>size)+"s"+wide+"[k] = int"+wide+"_t(int64_t("+a+") "+
               (add?"+":"-")+" int64_t(S1.s"+n+"["+i+"]))"+finish;
    }
    if(key==0x2e200400 && size<3) {
        auto n=to_string(8u<<size);
        return binary((q?16:8)>>size)+"u"+n+"[k] = uint"+n+"_t((uint64_t(S0.u"+n+
               "[k]) + uint64_t(S1.u"+n+"[k])) >> 1)"+finish;
    }
    if((key==0x0e20bc00 && (size<3 || q)) || (key==0x2e20a400 && size<3) ||
       (key==0x2e20f400 && (!size || (size==1 && q)))) {
        bool fp=key==0x2e20f400;
        unsigned es=fp?size+2:size;
        auto count=to_string((q?8:4)>>es),lane=(fp?"f":"u")+to_string(8u<<es);
        auto expr=[&](string name) {
            auto a=name+"."+lane+"[2 * k]",b=name+"."+lane+"[2 * k + 1]";
            if(fp) return "nx::fmax_("+a+", "+b+")";
            return u?a+" > "+b+" ? "+a+" : "+b:a+" + "+b;
        };
        return "{ V128 A_ = "+src+", B_ = "+vec(rm)+"; V128 r = nx::vzero(); for (int k = 0; k < "+
               count+"; k++) { r."+lane+"[k] = "+expr("A_")+"; r."+lane+"[k + "+count+"] = "+
               expr("B_")+"; } "+dst+" = r; }";
    }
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
