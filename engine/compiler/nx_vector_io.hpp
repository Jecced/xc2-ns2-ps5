// SPDX-License-Identifier: GPL-3.0-or-later
// 移植 nxrecomp 的 AdvSIMD 多寄存器访存。支持跨越 V31 和访问单独的元素。
#pragma once
#include "nx_memory.hpp"
namespace xc::compiler::nx {
inline string vector_io(uint32_t w) {
    if((w&0xbe000000u)!=0x0c000000u) return {};
    const unsigned rt=w&31,rn=(w>>5)&31,size=(w>>10)&3,rm=(w>>16)&31;
    const bool multiple=(w>>21)&1,load=(w>>22)&1,post=(w>>23)&1,q=(w>>30)&1;
    if(!post && rm) return {};
    const auto base=reg(rn,true,true);
    string body,wb;
    auto add=[&](const string& line) {if(!body.empty()) body+=' '; body+=line;};
    unsigned total=0;
    if(!(w&(1u<<24))) {
        if(multiple) return {};
        const unsigned op=(w>>12)&15,bytes=q?16:8;
        const unsigned count=op==7?1:op==10?2:op==6?3:op==2?4:0;
        if(count) {
            const auto n=to_string(bytes);
            for(unsigned k=0;k<count;k++) {
                auto a="a + "+to_string(k*bytes);
                if(load) add("V128 t"+to_string(k)+" = rdv("+a+", "+n+");");
                else add("wrv("+a+", &"+vec(rt+k)+", "+n+");");
            }
            if(load) for(unsigned k=0;k<count;k++) add(vec(rt+k)+" = t"+to_string(k)+";");
            total=bytes*count;
        } else {
            const unsigned fields=op==8?2:op==4?3:op==0?4:0;
            if(!fields || (size==3 && !q)) return {};
            body=string(load?"v_ldn":"v_stn")+"(c, a, "+to_string(rt)+", "+to_string(fields)+
                 ", "+to_string(size)+", "+to_string(q)+");";
            total=bytes*fields;
        }
    } else {
        const unsigned op=(w>>13)&7,s=(w>>12)&1;
        if(op>=6) {
            if(!load || s) return {};
            const unsigned fields=1+multiple+2*(op&1),bytes=1u<<size,lanes=(q?16:8)/bytes;
            total=bytes*fields;
            if(fields==1) {
                body="v_dup(&"+vec(rt)+", rd"+to_string(bytes*8)+"(a), "+to_string(size)+", "+to_string(lanes)+");";
            } else {
                add("V128 t_[4];");
                for(unsigned k=0;k<fields;++k)
                    add("t_["+to_string(k)+"] = nx::vld_repl<"+to_string(bytes)+", "+to_string(lanes)+
                        ">(a + "+to_string(bytes*k)+");");
                if(post) add(base+" += "+(rm==31?to_string(total)+"ull":reg(rm))+";");
                for(unsigned k=0;k<fields;++k) add(vec(rt+k)+" = t_["+to_string(k)+"];");
                return "{ uint64_t a = "+base+"; "+body+" }";
            }
        } else {
            unsigned es=op>>1;
            if(es==1 && (size&1)) return {};
            if(es==2 && size) {
                if(size!=1 || s) return {};
                es=3;
            }
            const unsigned index=((q<<3)|(s<<2)|size)>>es;
            const unsigned fields=1+multiple+2*(op&1),bytes=1u<<es;
            const auto bits=to_string(bytes*8);
            total=bytes*fields;
            if(fields==3) {
                if(load) add("V128 t_[4];");
                for(unsigned k=0;k<fields;++k) {
                    auto tmp="t_["+to_string(k)+"]",addr="a + "+to_string(bytes*k);
                    if(load) add(tmp+" = "+vec(rt+k)+"; nx::vld_lane<"+to_string(bytes)+">("+
                                 tmp+", "+addr+", "+to_string(index)+");");
                    else add("nx::vst_lane<"+to_string(bytes)+">("+addr+", "+vec(rt+k)+", "+to_string(index)+");");
                }
                if(post) add(base+" += "+(rm==31?to_string(total)+"ull":reg(rm))+";");
                if(load) for(unsigned k=0;k<fields;++k) add(vec(rt+k)+" = t_["+to_string(k)+"];");
                return "{ uint64_t a = "+base+"; "+body+" }";
            }
            if(load && fields>1) for(unsigned k=0;k<fields;k++)
                add("uint64_t e"+to_string(k)+" = rd"+bits+"(a + "+to_string(k*bytes)+");");
            for(unsigned k=0;k<fields;k++) {
                auto args="&"+vec(rt+k)+", "+to_string(es)+", "+to_string(index);
                if(load) add("vset("+args+", "+(fields==1?"rd"+bits+"(a)":"e"+to_string(k))+");");
                else add("wr"+bits+"("+(fields==1?"a":"a + "+to_string(k*bytes))+", vget("+args+"));");
            }
        }
    }
    if(post) wb=base+" += "+(rm==31?to_string(total)+"ULL":reg(rm))+";";
    return "{ uint64_t a = "+base+"; "+body+" "+wb+" }";
}
}
