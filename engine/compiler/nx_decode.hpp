// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "nx_atomic.hpp"
#include "nx_vector_io.hpp"
#include "nx_register.hpp"
#include "nx_simd.hpp"
#include "nx_flow.hpp"
namespace xc::compiler::nx {
inline string decode(uint32_t w,uint64_t pc,Flow& flow) {
    // UDF #imm16 明确触发来宾未定义指令异常。不能把其他未识别的编码归入此类。
    if((w>>16)==0) return "guest_trap(\"undefined instruction\", "+literal(pc)+");";
    switch((w>>25)&15) {
    case 4: case 6: case 12: case 14:
        // 仅支持 STG Xt,[Xt]，基址与标签来源相同，无偏移、无写回。
        if((w&0xfffffc00u)==0xd9200800u && (w&31)==((w>>5)&31)) {
            flow.storeTag=true;
            return "xc_stg("+reg(w&31,true,true)+");";
        }
        if((w&0xbe000000)==0x0c000000) return vector_io(w);
        if((w&0x3f000000)==0x08000000 || (w&0x3f200c00)==0x38200000) return atomic_memory(w);
        return memory(w,pc);
    case 5: case 8: case 9: return integer(w,pc);
    case 10: case 11: return flow.instruction(w,pc);
    case 13:
        if((w&0xffffffe0u)==0xdac143e0u) return flow.metadata_pc(w&31);
        if((w&0xffe0fc00u)==0x9ac03000u) {
            flow.extraAuth=true;
            return put(w&31,"xc_pacga("+reg(w>>5&31)+", "+reg(w>>16&31,true,true)+")");
        }
        if((w&0xffffe800u)==0xdac10000u)
            return flow.authenticate(w&31,w>>5&31,w&0x1000,w&0x400);
        return data_register(w);
    case 7: case 15: {
        auto text=scalar_fp(w);
        if(text.empty()) return vector_op(w);
        return text;
    }
    default: return {};
    }
}
}
