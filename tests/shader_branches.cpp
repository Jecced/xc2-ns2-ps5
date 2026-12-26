// SPDX-License-Identifier: GPL-3.0-or-later
#include "../engine/compiler/shader_branches.hpp"
#include <array>
#include <cassert>

int main() {
    using namespace xc::compiler;
    std::array<uint8_t,96> code{};
    std::array<uint8_t,88> ctrl{};
    auto put=[](auto& data,size_t n,uint32_t v) { std::memcpy(data.data()+n,&v,4); };
    Lowered ir;
    ir.instructions.resize(12);
    ir.offsets={0,2,4,8};
    // 合成含两组读表、移位和 BRX 的程序，第二次从表中间开始查。
    for(unsigned i:{0u,4u}) {
        ir.instructions[i]=0xef94001000070002ull | (uint64_t(i)<<20);
        ir.instructions[i+1]=0x3829000000070203ull;
        ir.instructions[i+2]=0xe25000000007020full;
    }
    put(ctrl,56,64); put(ctrl,60,12); put(ctrl,64,80);
    put(code,80,48); put(code,84,16); put(code,88,0);
    assert(shader_branches(ir,code,ctrl));
    assert((ir.branches==std::vector<uint32_t>{48,104,16,40,0,16}));
    assert(shader_pc(1)==24 && shader_pc(2)==40 && shader_pc(3)==48);
    auto invalid=[&] { assert(!shader_branches(ir,code,ctrl)); };
    put(ctrl,60,0); invalid();
    put(ctrl,60,12); put(ctrl,64,88); invalid();
    put(ctrl,64,60); invalid();
    put(ctrl,64,80); put(code,80,33); invalid();
    put(code,80,64); invalid();
    put(code,80,48); ir.offsets[3]=12; invalid();
    ir.offsets[3]=8; ir.instructions[5]^=1; invalid();
    ir.instructions[5]^=1; ir.instructions[4]^=1; invalid();
    ir.instructions.clear();
    assert(shader_branches(ir,{},{}) && ir.branches.empty());
}
