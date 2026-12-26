// SPDX-License-Identifier: GPL-3.0-or-later
// 合成一段只写深度的片元程序，使用正式的两段转换器。无游戏数据。
#include "spirv.hpp"
#include <array>
#include <cstdio>
#include <cstring>

namespace {
struct Program {
    std::vector<uint8_t> data = std::vector<uint8_t>(128);
    void emit(uint32_t x, uint32_t y, uint32_t z) {
        const uint32_t words[]{x,y,z,0};
        size_t start=data.size();
        data.resize(start+sizeof words);
        std::memcpy(data.data()+start,words,sizeof words);
    }
    void mov(unsigned reg, uint32_t value, unsigned guard=7) {
        emit(0x802u | (guard<<12) | (reg<<16), value, 0xf00);
    }
    void logic(unsigned dst, unsigned pd, unsigned value, unsigned guard=7) {
        // R2 与立即数按位与，第三个操作数为零寄存器。
        emit(0x812u | (guard<<12) | (dst<<16) | (2u<<24), value,
             255u | (0xc0u<<8) | (pd<<17) | (15u<<23));
    }
    bool write(const char* name) {
        emit(0x794d,0,7u<<23);
        data[0x4c]=2;
        std::array<uint8_t,216> control{};
        control[0x56]=1;
        uint32_t length=uint32_t(data.size());
        std::memcpy(control.data()+0x38,&length,4);
        auto ir=xc::compiler::translate(data,control);
        auto result=xc::compiler::vulkan(ir,data);
        if (!ir.error.empty() || !result.error.empty() || result.words.empty()) {
            std::fprintf(stderr,"%s: %s %s\n",name,ir.error.c_str(),result.error.c_str());
            return false;
        }
        auto* f=std::fopen(name,"wbx");
        if (!f) return false;
        bool ok=std::fwrite(result.words.data(),4,result.words.size(),f)==result.words.size();
        return !std::fclose(f) && ok;
    }
};
}
int main() {
    // 即使没有整数目的寄存器，条件输出也必须写入。检查零、非零与高位。
    for (unsigned i=0;i<3;i++) {
        Program p;
        p.mov(2,i==0?0u:i==1?4u:0x80000000u);
        p.logic(255,i,0x80000004u);
        p.mov(1,0x3e800000u,i+8);
        p.mov(1,0x3f400000u,i);
        if (!p.write(i==0?"zero.spv":i==1?"flag.spv":"high.spv")) return 1;
    }
    // 第一次运算覆盖输入并写 P0。后续带相反条件的写入不能生效。
    Program p;
    p.mov(2,0x3f400000u);
    p.logic(2,0,0x3f000000u);
    p.logic(2,0,0u,8);
    p.mov(1,0x3e800000u,8);
    p.emit(0x202u | (1u<<16),2u,0xf00);
    if (!p.write("both.spv")) return 2;
    Program q;
    q.mov(2,0x3f400000u);
    q.logic(1,7,0x3f000000u);
    if (!q.write("plain.spv")) return 3;
    // PLOP3 使用相同的条件输出。以真、真、假为输入，只选中表项 6。
    Program r;
    r.emit(0x781c,0,(8u<<8)|(7u<<23)|(7u<<13)|(15u<<4)|(4u<<17)|(7u<<20));
    r.mov(1,0x3e800000u,12);
    r.mov(1,0x3f400000u,4);
    return r.write("predicate.spv")?0:4;
}
