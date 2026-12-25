// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <string>

namespace xc::compiler {
// 仅匹配单寄存器 LSE 和 LDAPR。不能将成对独占访问误解为单次比较交换。
inline std::string extraOp(uint32_t w,uint64_t pc) {
    const unsigned rt=w&31,rn=(w>>5)&31,rs=(w>>16)&31,size=w>>30;
    auto x=[](unsigned r){return r==31?std::string("0ull"):"c->x["+std::to_string(r)+"]";};
    auto vec=[](unsigned r){return "c->v["+std::to_string(r)+"]";};
    if((w&0xbffffc00u)==0x2ef8f800u) {
        // 对每个半精度数翻转符号位，不改变 NaN 载荷。短向量清零高半部。
        std::string sign="0x8000800080008000ull";
        std::string expr="((uint64_t)"+vec(rn)+" ^ "+sign+")";
        if(w&(1u<<30)) expr="("+vec(rn)+" ^ (((__uint128_t)"+sign+" << 64) | "+sign+"))";
        return vec(rt)+" = "+expr+";";
    }
    const bool load=(w&0x3ffffc00u)==0x38bfc000u;
    const bool cas=(w&0x3fa07c00u)==0x08a07c00u;
    const bool rmw=(w&0x3f200c00u)==0x38200000u;
    if(!load && !cas && !rmw) return {};
    const unsigned op=(w>>12)&15;
    if(!load && !cas && op>3 && op!=8) return {};
    const bool acquire=load || ((w>>(cas?22:23))&1);
    const bool release=!load && ((w>>(cas?15:22))&1);
    const std::string order=acquire?(release?"__ATOMIC_ACQ_REL":"__ATOMIC_ACQUIRE"):
                                    (release?"__ATOMIC_RELEASE":"__ATOMIC_RELAXED");
    const std::string type="uint"+std::to_string(8u<<size)+"_t";
    const std::string addr=rn==31?"c->sp":x(rn);
    std::string code="{ "+type+" *xp=("+type+"*)(uintptr_t)"+addr+"; ";
    if(size) code+="if ((uintptr_t)xp & "+std::to_string((1u<<size)-1)+") rt_udf(c, "+std::to_string(pc)+"ull); ";
    code+=type+" prev=";
    if(load) code+="__atomic_load_n(xp,__ATOMIC_ACQUIRE); ";
    else if(cas) {
        code+=x(rs)+"; __atomic_compare_exchange_n(xp,&prev,("+type+")"+x(rt)+",0,"+order+
              (acquire?",__ATOMIC_ACQUIRE); ":",__ATOMIC_RELAXED); ");
    } else {
        const char* names[]={"fetch_add","fetch_and","fetch_xor","fetch_or"};
        code+="__atomic_"+std::string(op==8?"exchange_n":names[op])+"(xp,("+type+")"+
              (op==1?"~":"")+x(rs)+","+order+"); ";
    }
    const unsigned result=cas?rs:rt;
    code+=result==31?"(void)prev;":x(result)+"=prev;";
    return code+" }";
}
}
