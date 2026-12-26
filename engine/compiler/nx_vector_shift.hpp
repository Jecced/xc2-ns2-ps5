// SPDX-License-Identifier: GPL-3.0-or-later
// nxrecomp/lift/tier2 向量移位指令。移位量由编码元素宽度决定，舍入和饱和复用原引擎。
#pragma once
#include "nx_float.hpp"
namespace xc::compiler::nx {
inline string vector_shift(uint32_t w) {
    const unsigned size=(w>>22)&3,rm=(w>>16)&31,imm=(w>>16)&127,op=(w>>11)&31;
    const bool q=w&(1u<<30),u=w&(1u<<29),scalar=w&(1u<<28);
    auto d=vec(w&31),a=vec((w>>5)&31);
    const auto key=w&0xbf20fc00;
    auto loop=[](unsigned count,unsigned bits) {
        auto n=to_string(bits);
        return "; V128 r = nx::vzero(); for (int k = 0; k < "+to_string(count)+"; k++) r.u"+n+"[k] = uint"+n+"_t(";
    };
    auto end="); "+d+" = r; }";
    bool element=(w&0xbf00f400)==0x0f003000;
    if((element || key==0x0e209000) && (size==1 || size==2)) {
        const unsigned count=8>>size,bits=8<<size;
        auto n=to_string(bits),off="k + "+to_string(q?count:0);
        auto m=vec(element && size==1?rm&15:rm);
        auto lane=element?to_string((((w>>11)&1)<<(3-size))|(((w>>20)&3)>>(size-1))):off;
        return "{ V128 A_ = "+a+"; "+(element?"":"V128 B_ = "+m+"; ")+"V128 O = "+d+loop(count,bits*2)+
               "nx::n1_dmul<"+n+">(A_.u"+n+"["+off+"], "+(element?m:"B_")+".u"+n+"["+lane+"], O.u"+
               to_string(bits*2)+"[k], 1)"+end;
    }
    if((key==0x0e204c00 || key==0x0e205400 || key==0x0e205c00) && (q || size<3)) {
        auto n=to_string(8<<size);
        return "{ V128 S0 = "+a+"; V128 S1 = "+vec(rm)+"; V128 O = "+d+loop((q?16:8)>>size,8<<size)+
               "nx::n1_shl_reg<"+n+", true, "+((op&1)?"true":"false")+", "+((op&2)?"true":"false")+
               ">(S0.u"+n+"[k], S1.u"+n+"[k])"+end;
    }
    if((w&0x8f800400)!=0x0f000400 || imm<8) return {};
    const unsigned bits=std::bit_floor(imm);
    if((scalar && bits!=64) || (!q && bits==64)) return {};
    auto n=to_string(bits),old="O.u"+n+"[k]",src="S0.u"+n+"[k]";
    auto right=to_string(bits*2-imm),left=to_string(imm-bits);
    string expr;
    if(op==2 || op==4 || op==6) {
        if(op!=4) expr=old+" + ";
        expr+=string("nx::n1_")+(op==2?"shr":"rshr")+"<"+n+", "+(u?"false":"true")+">("+src+", "+right+")";
    } else if(u && (op==8 || op==10)) {
        expr=string("nx::n1_")+(op==8?"sri":"sli")+"<"+n+">("+src+", "+old+", "+(op==8?right:left)+")";
    } else if(u && op==12) expr="nx::n1_qshlu_imm<"+n+">("+src+", "+left+")";
    else if(!u && op==14) expr="nx::n1_qshl_imm<"+n+", true>("+src+", "+left+")";
    else return {};
    return "{ V128 S0 = "+a+"; V128 O = "+d+loop(scalar?1:(q?128:64)/bits,bits)+expr+end;
}
}
