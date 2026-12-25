// SPDX-License-Identifier: GPL-3.0-or-later
// 对应 nxrecomp/lift/a64.py、tier2/lse.py 以及 misc.py 的有序读取。
#pragma once
#include "nx_memory.hpp"
namespace xc::compiler::nx {
inline string atomic_memory(uint32_t w) {
    const unsigned size=w>>30,rs=(w>>16)&31,rt2=(w>>10)&31,rn=(w>>5)&31,rt=w&31;
    const bool wide=size==3,load=(w>>22)&1;
    const string base=reg(rn,true,true),bits=to_string(8<<size),type="uint"+bits+"_t";
    auto read=[&](unsigned i)->string {
        if(i==31) return wide?"0ull":"0u";
        return wide?reg(i):"uint32_t("+reg(i)+")";
    };
    auto write=[&](unsigned i,const string& e) {
        return i==31?"(void)("+e+");":reg(i)+(wide?" = uint64_t(":" = uint32_t(")+e+");";
    };
    if((w&0x3ffffc00u)==0x38bfc000u) return write(rt,"nx::ld_acq<"+type+">("+base+")");
    const string ptr="reinterpret_cast<"+type+"*>("+base+")";
    if((w&0x3fa07c00u)==0x08a07c00u) {
        return "{ "+type+" e_ = "+type+"("+read(rs)+"); __atomic_compare_exchange_n("+ptr+
            ", &e_, "+type+"("+read(rt)+"), false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST); "+write(rs,"e_")+" }";
    }
    if((w&0x3f200c00u)==0x38200000u) {
        const unsigned op=(w>>12)&15;
        if(op==8) return "{ "+type+" o_ = __atomic_exchange_n("+ptr+", "+type+"("+read(rs)+
                         "), __ATOMIC_SEQ_CST); "+write(rt,"o_")+" }";
        if(op>7) return {};
        static constexpr const char* ops[]={
            "__atomic_fetch_add(p_, v_, __ATOMIC_SEQ_CST)","__atomic_fetch_and(p_, T_(~v_), __ATOMIC_SEQ_CST)",
            "__atomic_fetch_xor(p_, v_, __ATOMIC_SEQ_CST)","__atomic_fetch_or(p_, v_, __ATOMIC_SEQ_CST)",
            "nx::amo_minmax<T_, true, true>(p_, v_)","nx::amo_minmax<T_, true, false>(p_, v_)",
            "nx::amo_minmax<T_, false, true>(p_, v_)","nx::amo_minmax<T_, false, false>(p_, v_)"};
        return "{ using T_ = "+type+"; T_* p_ = reinterpret_cast<T_*>("+base+"); T_ v_ = T_("+
               read(rs)+"); T_ o_ = "+ops[op]+"; "+(rt==31 && !(w&(1u<<23))?"(void)o_;":write(rt,"o_"))+" }";
    }
    if(((w>>24)&63)!=8 || (load && rs!=31)) return {};
    if(w&(1u<<21)) {
        if(size<2 || (w&(1u<<23))) return {};
        if(load) {
            if(wide) return "{ uint64_t a = "+base+"; uint64_t lo, hi; ldxp128(c, a, &lo, &hi); "+
                put(rt,"lo")+" "+put(rt2,"hi")+" }";
            return "{ uint64_t a = "+base+"; uint64_t v = __atomic_load_n((uint64_t *)(uintptr_t)a, __ATOMIC_ACQUIRE); "
                "c->ex_addr = a; c->ex_val = v; "+put(rt,"(uint32_t)v",false)+" "+put(rt2,"(uint32_t)(v >> 32)",false)+" }";
        }
        return put(rs,"stxp"+bits+"(c, "+base+", "+reg(rt,wide)+", "+reg(rt2,wide)+")",false);
    }
    if(rt2!=31) return {};
    if(w&(1u<<23)) {
        if(rs!=31) return {};
        if(load) return put(rt,"__atomic_load_n(("+type+" *)(uintptr_t)"+base+", __ATOMIC_ACQUIRE)");
        return "__atomic_store_n(("+type+" *)(uintptr_t)"+base+", ("+type+")"+reg(rt,wide)+", __ATOMIC_SEQ_CST);";
    }
    if(load) return "{ uint64_t a = "+base+"; c->ex_addr = a; c->ex_val = rd"+bits+"(a); "+put(rt,"c->ex_val")+" }";
    return put(rs,"stx"+bits+"(c, "+base+", "+reg(rt,wide)+")",false);
}
}
