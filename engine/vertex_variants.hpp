// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>

namespace xc::ps5 {
// 译码器将一些顶点输入先存入临时变量，再经函数按位转为整数。
// 只从 SPIR-V 的读取方式产生准备候选，实际绘制始终以顶点声明为准。
struct ScalarInputs {
    uint32_t first{},other{};
    void read(uint32_t slot,uint32_t component) {
        if(slot<16) (component==0?first:other)|=1u<<slot;
    }
    uint32_t mask() const { return first & ~other; }
};

// 当前清单每个顶点程序至多有两个这样的输入。每个位置保留浮点、无符号、
// 有符号三种解释。将来出现更多槽时只扩展单槽，避免组合数指数增长。
template<class Emit>
bool vertex_variants(uint32_t mask,Emit emit) {
    mask&=0xffffu;
    if(!mask) return true;
    const unsigned tail=mask&(mask-1);
    if(tail && (tail&(tail-1))) {
        for(unsigned bits=mask;bits;bits&=bits-1) {
            const unsigned bit=bits&-bits;
            if(!emit(bit,0u) || !emit(bit,bit)) return false;
        }
        return true;
    }
    for(unsigned slots=mask;slots;slots=(slots-1)&mask) {
        if(!emit(slots,0u)) return false;
        for(unsigned sign=slots;sign;sign=(sign-1)&slots)
            if(!emit(slots,sign)) return false;
    }
    return true;
}
}
