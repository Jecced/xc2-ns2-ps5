// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "ampere.hpp"
#include <cstring>

namespace xc::compiler {
// 原始 BRX 表给出的是 Ampere 指令字节地址。展开后前置一个 NOP，
// 每三个可执行槽前另有一个调度字。入口 NOP 位于 8，第一个有效槽位于 16。
inline uint32_t shader_pc(uint32_t index) {
    return 16+8*index+8*((index+1)/3);
}

inline bool shader_branches(Lowered& ir,std::span<const uint8_t> code,std::span<const uint8_t> ctrl) {
    ir.branches.clear();
    auto word=[](const uint8_t* src) { uint32_t v; std::memcpy(&v,src,4); return v; };
    for(size_t i=0;i<ir.instructions.size();++i) {
        uint64_t op=ir.instructions[i];
        if((op>>52)!=0xe25) continue;
        // 仅接受已验证的 CB1 读表模式。中间的算术指令不能回写目标寄存器。
        if(i<2 || ctrl.size()<0x44) return false;
        uint64_t load=ir.instructions[i-2],shift=ir.instructions[i-1];
        const unsigned reg=(op>>8)&255;
        if((load&0xffff0ff0000f0000ull)!=0xef94001000070000ull ||
           (load&255)!=reg || (shift>>48)!=0x3829 || (shift&255)==reg) return false;
        const uint32_t bytes=word(ctrl.data()+0x3c),pos=word(ctrl.data()+0x40);
        const uint32_t offset=(load>>20)&65535;
        if(!bytes || bytes>256 || (bytes|pos|offset)&3 || offset>=bytes ||
           pos<word(ctrl.data()+0x38) || pos>code.size() || bytes>code.size()-pos) return false;
        if(!ir.branches.empty()) continue;
        for(uint32_t j=0;j<bytes;j+=4) {
            uint32_t target=word(code.data()+pos+j);
            if(target%16 || target/16>=ir.offsets.size()) return false;
            uint32_t dest=ir.offsets[target/16];
            if(dest>=ir.instructions.size() || dest>=65536) return false;
            ir.branches.push_back(target);
            ir.branches.push_back(shader_pc(dest));
        }
    }
    return true;
}
}
