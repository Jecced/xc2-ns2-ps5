// SPDX-License-Identifier: GPL-3.0-or-later
// 移植自 xc2-ns2-recomp 的 nxrecomp/lift/a64.py（源自 smo-recomp、ssbu-recomp）。
// 直接生成使用 nxrecomp Ctx 的语句。未覆盖和保留编码返回空串，禁止当作空操作。
#pragma once
#include <bit>
#include <charconv>
#include <cstdint>
#include <string>

namespace xc::compiler::nx {
using std::string;
using std::to_string;

inline string literal(uint64_t value) {
    char buf[16];
    auto end=std::to_chars(buf,buf+sizeof buf,value,16).ptr;
    return "0x"+string(buf,end)+"ULL";
}

inline uint64_t ones(unsigned n) {
    return n==64?UINT64_MAX:(uint64_t{1}<<n)-1;
}

struct Masks {uint64_t write=0,top=0;};
inline bool decode_masks(unsigned n,unsigned s,unsigned r,unsigned width,bool logical,Masks& out) {
    if(n>1 || s>63 || r>63 || (width!=32 && width!=64)) return false;
    unsigned size=std::bit_floor((n<<6)|(~s&63u));
    if(size<2 || size>width) return false;
    s&=size-1;
    r&=size-1;
    if(logical && s==size-1) return false;
    auto a=ones(s+1),b=ones(((s-r)&(size-1))+1);
    if(r) a=((a>>r)|(a<<(size-r)))&ones(size);
    out={};
    for(unsigned i=0;i<width;i+=size) {
        out.write|=a<<i;
        out.top|=b<<i;
    }
    return true;
}

inline string integer(uint32_t w,uint64_t pc) {
    const unsigned rd=w&31,rn=(w>>5)&31,rm=(w>>16)&31,op=(w>>29)&3;
    const bool wide=w>>31,sub=op&2,flags=op&1;
    const unsigned width=wide?64:32,amount=(w>>10)&63,shift=(w>>22)&3;
    const string size=to_string(width),type="uint"+size+"_t";
    auto reg=[&](unsigned i,bool sp=false,bool x=false)->string {
        if(i==31 && !sp) return (wide||x)?"0ULL":"0U";
        string value="c->x["+to_string(i)+"]";
        return (wide||x)?value:"(uint32_t)"+value;
    };
    auto put=[&](const string& e,bool sp=false,bool x=false) {
        if(rd==31 && !sp) return "(void)("+e+");";
        return reg(rd,true,true)+" = ("+(x?"uint64_t":type)+")("+e+");";
    };
    auto logic=[&](const string& b,bool sp) {
        auto e=reg(rn)+" "+string(1,"&|^&"[op])+" "+b;
        return op==3?put("logic"+size+"(c, "+e+")"):put(e,sp);
    };
    const unsigned group=(w>>25)&15;
    if(group==8 || group==9) {
        const unsigned n=(w>>22)&1,r=(w>>16)&63;
        Masks m;
        switch((w>>23)&7) {
        case 0: case 1: {
            // ADR/ADRP 的结果总是 64 位。用无符号回绕处理负偏移。
            uint64_t imm=(((w>>5)&0x7ffffu)<<2)|op;
            imm=(imm^0x100000u)-0x100000u;
            return put(literal(wide?(pc&~uint64_t{4095})+(imm<<12):pc+imm),false,true);
        }
        case 2: {
            auto imm=to_string(((w>>10)&4095u)<<(n?12:0))+"ULL";
            if(flags) return put("adds"+size+"(c, "+reg(rn,true)+", "+
                (sub?"~("+type+")"+imm:imm)+", "+(sub?"1":"0")+")");
            return put(reg(rn,true)+(sub?" - ":" + ")+imm,true);
        }
        case 4:
            if(!decode_masks(n,amount,r,width,true,m)) return {};
            return logic(literal(m.write),true);
        case 5: {
            unsigned bits=((w>>21)&3)*16;
            if(bits>=width || op==1) return {};
            auto imm=literal(uint64_t((w>>5)&65535u)<<bits);
            if(!op) return put("~("+imm+")");
            if(op==2) return put(imm);
            return put("("+reg(rd)+" & ~"+literal(uint64_t{65535}<<bits)+") | "+imm);
        }
        case 6: {
            if(op==3 || n!=wide || amount>=width || r>=width ||
               !decode_masks(n,amount,r,width,false,m)) return {};
            string dst=op==1?reg(rd):"0";
            string top=op==0?"((s >> "+to_string(amount)+") & 1 ? ~("+type+")0 : 0)":dst;
            return "{ "+type+" s = "+reg(rn)+"; "+type+" bot = ("+dst+" & ~"+literal(m.write)+
                   ") | (ror"+size+"(s, "+to_string(r)+") & "+literal(m.write)+"); "+type+
                   " top = "+top+"; "+put("(top & ~"+literal(m.top)+") | (bot & "+literal(m.top)+")")+" }";
        }
        case 7:
            if(op || n!=wide || (w&(1u<<21)) || amount>=width) return {};
            if(!amount) return put(reg(rm));
            return put("("+reg(rm)+" >> "+to_string(amount)+") | ("+reg(rn)+" << "+to_string(width-amount)+")");
        default: return {};
        }
    }
    if(group!=5) return {};
    const bool arithmetic=w&(1u<<24),ext=w&(1u<<21);
    string b=reg(rm);
    if(arithmetic && ext) {
        const unsigned option=(w>>13)&7,count=(w>>10)&7;
        if(shift || count>4) return {};
        static constexpr const char* casts[]={
            "(uint64_t)(uint8_t)","(uint64_t)(uint16_t)","(uint64_t)(uint32_t)","(uint64_t)",
            "(uint64_t)(int64_t)(int8_t)","(uint64_t)(int64_t)(int16_t)",
            "(uint64_t)(int64_t)(int32_t)","(uint64_t)"};
        b="("+string(casts[option])+reg(rm,false,true)+")";
        if(count) b="("+b+" << "+to_string(count)+")";
        b="("+type+")"+b;
    } else {
        if(amount>=width || (arithmetic && shift==3)) return {};
        if(amount) {
            auto k=to_string(amount);
            if(shift<2) b="("+b+(shift?" >> ":" << ")+k+")";
            else if(shift==2) b="("+type+")((int"+size+"_t)"+b+" >> "+k+")";
            else b="ror"+size+"("+b+", "+k+")";
        }
        if(!arithmetic) return logic(ext?"~"+b:b,false);
    }
    auto a=reg(rn,ext);
    if(flags) return put("adds"+size+"(c, "+a+", "+(sub?"~("+b+")":b)+", "+(sub?"1":"0")+")");
    return put(a+(sub?" - ":" + ")+b,ext);
}
}
