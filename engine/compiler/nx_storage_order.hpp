// SPDX-License-Identifier: GPL-3.0-or-later
// 描述符的载入顺序不一定等于全局内存的访问顺序。这里只处理顶点阶段的直接寻址。
#pragma once
#include <array>
#include <cstring>
#include <cstdint>
#include <span>
namespace xc::compiler {
// LEA 低字与 IMAD.X 高字分开计算时，跟踪进位谓词及其对应的描述符。
// 连续的 IADD3 高字路径仍按相对地址处理。
inline bool storage_carry(std::span<const uint8_t> code,unsigned begin,unsigned end) {
    std::array<unsigned,7> high{},dest{};
    for(size_t p=128;p+16<=code.size();p+=16) {
        uint64_t bits;
        std::memcpy(&bits,code.data()+p,8);
        uint32_t flags;
        std::memcpy(&flags,code.data()+p+8,4);
        const unsigned off=(bits>>38)&65535,bank=(bits>>54)&31,rd=(bits>>16)&255;
        const unsigned output=(flags>>17)&7,input=(flags>>23)&7;
        if((bits&4095)==0xa11 && !(flags&(1<<16)) && output<7) {
            high[output]=!bank && off>=begin && off<end && !((off-begin)&15)?off+4:0;
            dest[output]=rd+1;
        }
        if((bits&4095)==0x624 && !bank && ((bits>>24)&255)==255 && input<7 &&
           (flags&~0x07800000u)==0x000e06ff && off && off==high[input] && rd==dest[input]) return true;
    }
    return false;
}
inline unsigned first_vertex_storage(std::span<const uint8_t> code,unsigned begin,unsigned end) {
    std::array<unsigned,256> regs{};
    std::array<unsigned,64> uniform{};
    for(size_t p=128;p+16<=code.size();p+=16) {
        uint64_t bits;
        std::memcpy(&bits,code.data()+p,8);
        const unsigned op=bits&4095,dst=(bits>>16)&255,src=(bits>>24)&255;
        if(op==0x381) return regs[src];
        if(op==0x981) return uniform[(bits>>32)&63];
        if(op==0x986 || op==0x386 || op==0x947 || op==0x94d) break;
        const unsigned off=(bits>>38)&65535,bank=(bits>>54)&31;
        const unsigned word=(!bank && off>=begin && off<end && !((off-begin)&15))?off/4:0;
        if(op==0xab9 && dst<63) uniform[dst]=((code[p+9]>>1)&7)==5?word:0;
        else if(dst!=255) regs[dst]=op==0xa10?word:0;
    }
    return 0;
}
}
