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
}
