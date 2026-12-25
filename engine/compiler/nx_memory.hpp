// SPDX-License-Identifier: GPL-3.0-or-later
// 按 xc2-ns2-recomp 的 nxrecomp/lift/a64.py 移植。寄存器 31 作基址时为 SP。
#pragma once
#include "nx_integer.hpp"

namespace xc::compiler::nx {
inline string reg(unsigned i,bool wide=true,bool sp=false) {
    if(i==31 && !sp) return wide?"0ULL":"0U";
    return string(wide?"":"(uint32_t)")+"c->x["+to_string(i)+"]";
}
inline string put(unsigned i,const string& value,bool wide=true) {
    if(i==31) return "(void)("+value+");";
    return reg(i)+(wide?" = (uint64_t)(":" = (uint32_t)(")+value+");";
}
inline int signed_field(uint32_t value,unsigned width) {
    const unsigned sign=1u<<(width-1);
    return int(value&(sign-1))-int(value&sign);
}
inline string vec(unsigned i) {return "c->v["+to_string(i&31)+"]";}
inline string offset(int bytes) {return "(uint64_t)"+to_string(bytes)+"LL";}

inline string memory(uint32_t w,uint64_t pc) {
    const unsigned group=(w>>25)&15;
    if(group!=4 && group!=6 && group!=12 && group!=14) return {};
    const bool v=(w>>26)&1,load=(w>>22)&1;
    const unsigned g=(w>>27)&7,rt=w&31,rn=(w>>5)&31,rt2=(w>>10)&31,rm=(w>>16)&31;
    const unsigned size=w>>30,op=(w>>22)&3;
    const string base=reg(rn,true,true);
    string pre,post,body;
    auto block=[&](){return "{ "+pre+" "+body+" "+post+" }";};
    if(g==5) {
        const unsigned mode=(w>>23)&3;
        if(size==3 || (!v && size==1 && !load)) return {};
        int bytes=v?(4<<size):(size==2?8:4);
        const int distance=signed_field(w>>15,7)*bytes;
        const string n=to_string(bytes),bits=to_string(8*bytes);
        if(mode==3) pre=base+" += "+offset(distance)+";";
        if(mode==1) post=base+" += "+offset(distance)+";";
        body="uint64_t a = "+base+" + "+offset((mode&1)?0:distance)+"; ";
        // 两个源先同时取出，防止目标与基址重叠时破坏第二次读取。
        if(v && load) {
            body+="V128 t1 = rdv(a, "+n+"), t2 = rdv(a + "+n+", "+n+"); "+vec(rt)+" = t1; "+vec(rt2)+" = t2;";
        } else if(v) {
            body+="wrv(a, &"+vec(rt)+", "+n+"); wrv(a + "+n+", &"+vec(rt2)+", "+n+");";
        } else if(load) {
            string read=size==1?"(uint64_t)(int64_t)(int32_t)rd32":"rd"+bits;
            body+="uint64_t t1 = "+read+"(a), t2 = "+read+"(a + "+n+"); "+put(rt,"t1")+" "+put(rt2,"t2");
        } else {
            body+="wr"+bits+"(a, "+reg(rt,bytes==8)+"); wr"+bits+"(a + "+n+", "+reg(rt2,bytes==8)+");";
        }
        return block();
    }
    if(g==7) {
        const bool scaled=(w>>24)&1,indexed=(w>>21)&1;
        const unsigned mode=(w>>10)&3;
        if(v && op>=2 && size) return {};
        if(!v && op==3 && size>=2) return {};
        const unsigned scale=v && op>=2?4:size;
        string address=base;
        if(scaled) address+=" + "+to_string(((w>>10)&4095u)<<scale)+"ULL";
        else if(!indexed) {
            const auto imm=offset(signed_field(w>>12,9));
            if(mode==0) address+=" + "+imm;
            else if(mode==1) post=base+" += "+imm+";";
            else if(mode==3) pre=base+" += "+imm+";";
            else return {};
        } else {
            const unsigned option=(w>>13)&7;
            if(mode!=2 || !(option&2)) return {};
            string cast=option==2?"(uint64_t)(uint32_t)":option==6?"(uint64_t)(int64_t)(int32_t)":"(uint64_t)";
            auto index="("+cast+reg(rm)+")";
            if(scale && (w&4096)) index="("+index+" << "+to_string(scale)+")";
            address+=" + "+index;
        }
        if(!v && size==3 && op==2) return ";"; // PRFM
        body="uint64_t a = "+address+"; ";
        if(v) {
            const string n=to_string(1u<<scale);
            body+=load?vec(rt)+" = rdv(a, "+n+");":"wrv(a, &"+vec(rt)+", "+n+");";
        } else {
            const auto bits=to_string(8<<size);
            if(!op) body+="wr"+bits+"(a, "+reg(rt,size==3)+");";
            else if(op==1) body+=put(rt,"rd"+bits+"(a)");
            else body+=put(rt,"(int64_t)(int"+bits+"_t)rd"+bits+"(a)",op==2);
        }
        return block();
    }
    if(g==3 && !(w&(1u<<24))) {
        auto address=literal(pc+signed_field(w>>5,19)*4);
        if(v) return size==3?"":vec(rt)+" = rdv("+address+", "+to_string(4<<size)+");";
        if(size==3) return ";";
        string read=size==2?"(int64_t)(int32_t)rd32":size?"rd64":"rd32";
        return put(rt,read+"("+address+")");
    }
    return {};
}
}
