// SPDX-License-Identifier: GPL-3.0-or-later
// 自制三项跳转表，包含重复目标。只读取合成数据，绝不执行来宾指令。
#include "nx_jump.hpp"
#include <cassert>
#include <cstring>
#include <vector>
int main() {
    constexpr uint64_t base=0x100000000ull;
    // cmp w0,#2 / b.hi / adr x1,table / adr x2,case0 / ldrb / add / br x2
    const uint32_t ops[]={0x7100081f,0x54000108,0x10000101,0x10000082,0x38604823,
                          0x8b030842,0xd61f0040,0xd503201f,0xd503201f,0xd65f03c0};
    std::vector<uint8_t> bytes(sizeof ops+3);
    std::memcpy(bytes.data(),ops,sizeof ops);
    bytes[41]=bytes[42]=1;
    xc::compiler::nx::JumpReader reader(bytes,base);
    auto read=[&]{return reader.targets(base,base+40,base+24,2);};
    assert((read()==std::set<uint64_t>{base+28,base+32}));
    assert(reader.targets(base,base+40,base+24,4).empty());
    assert(reader.targets(base,base+40,base+23,2).empty());
    bytes[42]=3;
    assert(read().empty());
    bytes[42]=1;
    xc::compiler::nx::JumpReader truncated(std::span<const uint8_t>(bytes).first(42),base);
    assert(truncated.targets(base,base+40,base+24,2).empty());
    bytes[4]=0; // 仅比较相等，无法证明上界
    assert(read().empty());
    auto extended=bytes;
    extended.insert(extended.end(),{0xff,2,0xff,0xff,0xff,0xff,0});
    xc::compiler::nx::JumpReader scan(extended,base);
    assert((scan.targets(base,base+40,base+24,2)==std::set<uint64_t>{base+28,base+32,base+36}));
    // adr x1,table / ldr x3,[x1,x0,lsl #3] / br x3
    const uint32_t indexed[]={0x10000081,0xf8607823,0xd61f0060,0xd503201f,0,0};
    std::vector<uint8_t> slots(sizeof indexed);
    std::memcpy(slots.data(),indexed,sizeof indexed);
    xc::compiler::nx::JumpReader table(slots,base);
    auto tail=[&](uint64_t ptr) {
        return table.loaded_tail(base,base+16,base+8,3,[&](uint64_t off){assert(off==16);return ptr;});
    };
    assert(!tail(base+4) && tail(base+16));
    slots[4]=0xe3; slots[5]=0x03; slots[6]=0x40; slots[7]=0xf9; // ldr x3,[sp]
    assert(!tail(base+16));
    // cbz x0,转发 / mov x1,xzr / retab / 转发: mov x3,x1 / autibsp / br x3
    const uint32_t route[]={0xb4000060,0xaa1f03e1,0xd65f0fff,0xaa0103e3,0xd50323ff,0xd61f0060};
    std::vector<uint8_t> path(sizeof route);
    auto parameter=[&](uint32_t alternate) {
        std::memcpy(path.data(),route,sizeof route);
        std::memcpy(path.data()+8,&alternate,4);
        xc::compiler::nx::JumpReader graph(path,base);
        return graph.argument_tail(base,base+sizeof route,base+20,3);
    };
    assert(parameter(0xd65f0fff));
    assert(!parameter(0xd503201f)); // 第二条路径改写了参数
    assert(!parameter(0x17fffffe)); // 回边
    assert(!parameter(0xd63f0100)); // blr x8
}
