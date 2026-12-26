// SPDX-License-Identifier: GPL-3.0-or-later
// 对应 nxrecomp/jumptables.py 的间接尾调用。只接受当前直线段可追溯的寄存器。
#pragma once
#include <cstdint>
namespace xc::compiler::nx {
// 仅允许常规 BL/BLR 以不可返回的调用结束。意外返回仍需由运行时报告越界。
constexpr bool guarded_call(uint32_t w) {
    return (w&0xfc000000)==0x94000000 ||
           ((w&0xfffffc1f)==0xd63f0000 && ((w>>5)&31)!=31);
}
// 3.0.1 的 rtld 额外入口由 xc2_boot.cpp 的入口回调完整处理。
// 只接受已登记、仅一条 B.EQ 的这一处。保留原分支及意外落空时的错误路径。
constexpr bool rtld_hook_tail(unsigned index,uint64_t start,uint64_t end,uint32_t w,bool hooked) {
    return index==3 && start==0x1470 && end==0x1474 && hooked && (w&0xff00001f)==0x54000000;
}
template<class Read,class IsTarget>
bool tail_call(uint64_t start,uint64_t pc,unsigned branch_reg,Read read,IsTarget target) {
    if(branch_reg>=29 || pc<start || (pc-start)%4) return false;
    unsigned reg=branch_reg;
    for(unsigned depth=0;pc>start;++depth) {
        if(depth>=32 || target(pc)) return false;
        pc-=4;
        const uint32_t w=read(pc);
        const unsigned rd=w&31,rn=(w>>5)&31;
        if(w==0xd503201f) continue;
        // 非回写的 64 位 LDR/LDUR。栈上的暂存值可能来自函数内跳转表。
        if((w&0xffc00000)==0xf9400000 || (w&0xffe00c00)==0xf8400000) {
            if(rd==reg) return rn<29;
            continue;
        }
        if((w&0xffe0ffe0)==0xaa0003e0) {
            if(rd==reg) {
                reg=(w>>16)&31;
                if(reg>=29) return false;
            }
            continue;
        }
        // 移动常量或普通加减，只有不影响目标寄存器时才可越过。
        if((w&0x7f800000)==0x52800000 || (w&0x1f800000)==0x11000000) {
            if(rd==reg) return false;
            continue;
        }
        return false;
    }
    return reg<8 && !target(start);
}
}
