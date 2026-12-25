// SPDX-License-Identifier: GPL-3.0-or-later
// 对应 nxrecomp/lift/a64.py 的标量浮点部分。保留 fpexact 对有符号零、NaN 和融合乘加的处理。
#pragma once
#include "nx_memory.hpp"
#include <cmath>
namespace xc::compiler::nx {
inline double fp_value(unsigned imm) {
    const int exp=int(((imm>>4)&7)^4)-7;
    return std::ldexp((imm&128?-1.0:1.0)*(16+(imm&15)),exp);
}
inline string decimal(double value) {
    char buf[64];
    auto fmt=std::abs(value)>=1e16 || std::abs(value)<1e-4?
        std::chars_format::scientific:std::chars_format::fixed;
    auto end=std::to_chars(buf,buf+sizeof buf,value,fmt);
    if(end.ec!=std::errc{}) return {};
    string out(buf,end.ptr);
    if(out.find_first_of(".e")==string::npos) out+=".0";
    return out;
}
inline string scalar_fp(uint32_t w) {
    const unsigned rd=w&31,rn=(w>>5)&31,rm=(w>>16)&31,ty=(w>>22)&3,low=(w>>10)&63;
    const bool wide=w>>31;
    if(((w>>24)&127)!=30 && (w>>24)!=31) return {};
    const string f=ty?"df[0]":"f[0]",ft=ty?"double":"float",n=ty?"64":"32";
    const auto a=vec(rn)+"."+f,b=vec(rm)+"."+f,d="vzero(&"+vec(rd)+"); "+vec(rd)+".";
    auto write=[&](const string& e){return "{ "+ft+" t = "+e+"; "+d+f+" = t; }";};
    auto neg=[&](const string& x){return "fp_neg"+n+"("+x+")";};
    if((w>>24)==31) {
        if(ty>1) return {};
        auto r=vec((w>>10)&31)+"."+f;
        const bool sub=w&0x8000,flip=w&(1u<<21);
        return write("fp_fma"+n+"("+(sub!=flip?neg(a):a)+", "+b+", "+(flip?neg(r):r)+")");
    }
    const unsigned opcode=rm&7,mode=rm>>3;
    const bool scaled=!(w&(1u<<21));
    if(scaled || !low) {
        const unsigned power=64-low;
        if(!scaled && ty==2 && mode==1) {
            if(opcode==6) return put(rd,vec(rn)+".d[1]");
            if(opcode==7) return vec(rd)+".d[1] = "+reg(rn)+";";
        }
        if(ty>1 || (scaled && !wide && power>32)) return {};
        if(!mode && (opcode==2 || opcode==3)) {
            string x=reg(rn,wide);
            if(opcode==2) x=string(wide?"(int64_t)":"(int32_t)")+x;
            if(scaled) x+=" * ("+ft+")"+decimal(std::ldexp(1.0,-int(power)));
            return write("("+ft+")"+x);
        }
        if(scaled && (mode!=3 || opcode>1)) return {};
        if(!mode && opcode==6) return put(rd,vec(rn)+(wide?".d[0]":".w[0]"),wide);
        if(!mode && opcode==7) return "{ uint64_t t = "+reg(rn,wide)+"; "+d+(wide?"d[0]":"w[0]")+" = t; }";
        const char* round[]={"rint","ceil","floor","trunc"};
        bool away=mode==0 && (opcode==4 || opcode==5);
        if(!away && opcode>1) return {};
        string x="(double)"+a;
        if(scaled) x+=" * "+decimal(std::ldexp(1.0,power));
        return put(rd,string("f2")+(opcode&1?"u":"s")+(wide?"64":"32")+"("+
                      (away?"round":round[mode])+"("+x+"))",wide);
    }
    if(wide) return {};
    const unsigned op=(w>>15)&63;
    if((low&31)==16) {
        if(ty<2 && op==7)
            return "{ uint16_t t = f"+n+"_to_half("+a+"); "+d+"h[0] = t; }";
        if((ty<2 || ty==3) && (op==4 || op==5)) {
            const string dst=op==5?"double":"float",member=op==5?"df[0]":"f[0]";
            const string expr=ty==3?string(op==5?"half_to_f64":"half_to_f32")+"("+vec(rn)+".h[0])":
                              string(op==5?"fp_s2d":"fp_d2s")+"("+a+")";
            return "{ "+dst+" t = "+expr+"; "+d+member+" = t; }";
        }
    }
    if(ty>1) return {};
    if((low&3)==2) {
        const unsigned k=low>>2;
        const char* fn[]={"mul","div","add","sub"};
        if(k<4) return write("fp_"+string(fn[k])+n+"("+a+", "+b+")");
        if(k<8) return write("fp_maxmin"+n+"("+a+", "+b+", "+to_string(k&1)+", "+to_string((k>>1)&1)+")");
        if(k==8) return write(neg("fp_mul"+n+"("+a+", "+b+")"));
        return {};
    }
    if((low&31)==16) {
        if(!op) return write(a);
        if(op==1) return write("fp_abs"+n+"("+a+")");
        if(op==2) return write(neg(a));
        if(op==3) return write("fp_sqrt"+n+"("+a+")");
        if(op>=8 && op<=15 && op!=13) {
            const unsigned modes[]={0,3,2,4,1,0,0,0};
            return write("fp_frint"+n+"("+a+", "+to_string(modes[op-8])+")");
        }
        return {};
    }
    if((low&15)==8) return "fcmp(c, (double)"+a+", (double)"+((rd&8)?"0":b)+");";
    if((low&7)==4) return write("("+ft+")"+decimal(fp_value((w>>13)&255)));
    const auto check="cond(c, "+to_string(low>>2)+")";
    if((low&3)==1) return "if ("+check+") fcmp(c, (double)"+a+", (double)"+b+"); else set_nzcv(c, "+to_string(rd&15)+");";
    if((low&3)==3) return write(check+" ? "+a+" : "+b);
    return {};
}
}
