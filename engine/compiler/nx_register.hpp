// SPDX-License-Identifier: GPL-3.0-or-later
// 对应 nxrecomp/lift/a64.py 的 dp_reg，包括乘加、比较选择、变长移位和位操作。
#pragma once
#include "nx_memory.hpp"
namespace xc::compiler::nx {
inline string data_register(uint32_t w) {
    if(((w>>25)&15)!=13) return {};
    const unsigned rd=w&31,rn=(w>>5)&31,ra=(w>>10)&31,rm=(w>>16)&31;
    const unsigned group=(w>>21)&15,op=(w>>10)&63;
    const bool wide=w>>31,sub=w&(1u<<30),flags=w&(1u<<29);
    const auto a=reg(rn,wide),b=reg(rm,wide),n=to_string(wide?64:32),type="uint"+n+"_t";
    const string cc=to_string((w>>12)&15);
    if(group>=8) {
        if(sub || flags) return {};
        const unsigned kind=group&7;
        const string sign=w&32768?" - ":" + ";
        if(!kind) return put(rd,reg(ra,wide)+sign+a+" * "+b,wide);
        if(!wide) return {};
        if(kind==1) return put(rd,reg(ra)+sign+"(uint64_t)((int64_t)(int32_t)"+reg(rn,false)+
                                  " * (int64_t)(int32_t)"+reg(rm,false)+")");
        if(kind==5) return put(rd,reg(ra)+sign+"(uint64_t)"+reg(rn,false)+" * (uint64_t)"+reg(rm,false));
        if((kind==2 || kind==6) && !(w&32768))
            return put(rd,string(kind==2?"smulh(":"umulh(")+a+", "+b+")");
    }
    if(group==0 && !op) {
        auto rhs=sub?"~"+b:b;
        return put(rd,flags?"adds"+n+"(c, "+a+", "+rhs+", c->C)":a+" + "+rhs+" + c->C",wide);
    }
    if(group==2 && flags && !(w&0x410)) {
        auto rhs=string(sub?"~(":"(")+type+")"+((w&2048)?to_string(rm)+"ULL":b);
        return "if (cond(c, "+cc+")) (void)adds"+n+"(c, "+a+", "+rhs+", "+to_string(sub)+
               "); else set_nzcv(c, "+to_string(w&15)+");";
    }
    if(group==4 && !flags && !(w&2048)) {
        auto rhs=sub?((op&1)?"("+type+")0 - "+b:"~"+b):((op&1)?b+" + 1":b);
        return put(rd,"cond(c, "+cc+") ? "+a+" : "+rhs,wide);
    }
    if(group!=6 || flags) return {};
    if(!sub) {
        if(op>=16 && op<=23 && wide==((op&3)==3)) {
            auto src=[](unsigned i,bool x)->string {
                if(i==31) return x?"0ull":"0u";
                return x?reg(i):"uint32_t("+reg(i)+")";
            };
            const string expr="nx::crc32<"+to_string(1u<<(op&3))+">("+src(rn,false)+", "+src(rm,wide)+
                ", "+((op&4)?"0x82f63b78u":"0xedb88320u")+")";
            return rd==31?"(void)("+expr+");":reg(rd)+" = uint32_t("+expr+");";
        }
        const string count="("+b+" & "+to_string(wide?63:31)+")";
        switch(op) {
        case 2: return put(rd,b+" ? "+a+" / "+b+" : 0",wide);
        case 3: return put(rd,"sdiv"+n+"("+a+", "+b+")",wide);
        case 8: return put(rd,a+" << "+count,wide);
        case 9: return put(rd,a+" >> "+count,wide);
        case 10: return put(rd,"(int"+n+"_t)"+a+" >> "+count,wide);
        case 11: return put(rd,"ror"+n+"("+a+", "+count+")",wide);
        default: return {};
        }
    }
    if(rm || op>5 || (!wide && op==3)) return {};
    const string fn[]={"rbit"+n,"rev16_"+n,wide?"rev32_64":"bswap32","bswap64","clz"+n,"cls"+n};
    return put(rd,fn[op]+"("+a+")",wide);
}
}
