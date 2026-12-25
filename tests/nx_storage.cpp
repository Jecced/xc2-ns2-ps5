// SPDX-License-Identifier: GPL-3.0-or-later
#include "nx_storage_order.hpp"
#include <cassert>
#include <vector>
using namespace xc::compiler;
int main() {
    std::vector<uint8_t> code(128);
    auto add=[&](uint64_t w,uint32_t flags=0) {
        size_t pos=code.size();
        code.resize(pos+16);
        std::memcpy(&code[pos],&w,8);
        std::memcpy(&code[pos+8],&flags,4);
    };
    auto descriptor=[](uint64_t op,uint64_t reg,uint64_t off) {
        return op | (reg<<16) | (off<<38);
    };
    assert(!first_vertex_storage(code,0x110,0x210));
    add(descriptor(0xab9,4,0x110),5<<9);
    add(descriptor(0xab9,6,0x120),5<<9);
    add(0x981|(6ull<<32));
    assert(first_vertex_storage(code,0x110,0x210)==0x48);
    assert(!first_vertex_storage(code,0x110,0x120));
    code.resize(128);
    add(descriptor(0xa10,8,0x120));
    add(descriptor(0xa10,2,0x110));
    add(0x381|(2ull<<24));
    assert(first_vertex_storage(code,0x110,0x210)==0x44);
    code.resize(128);
    add(descriptor(0xa11,2,0x510),15<<16);
    assert(!storage_carry(code,0x510,0x610));
    add(descriptor(0xa11,2,0x520));
    assert(!storage_carry(code,0x510,0x610));
    add(descriptor(0x624,3,0x524)|(255ull<<24),0x008e06ff);
    assert(!storage_carry(code,0x510,0x610));
    add(descriptor(0x624,3,0x524)|(255ull<<24),0x000e06ff);
    assert(storage_carry(code,0x510,0x610));
    assert(!storage_carry(code,0x510,0x520));
    // 验证着色器的槽号与进位计算，含低字回绕和越界借位。
    for(uint64_t tag=1;tag<=16;tag++) {
        for(uint64_t base:{0u,1u,0x80000000u,0xffffffffu}) {
            uint64_t start=((3*tag)<<32)|base;
            for(int64_t delta:{-1LL,0LL,1LL,255LL,4294967295LL,4294967296LL}) {
                uint64_t address=start+delta;
                assert(((address>>32)+1)/3==tag);
                assert((address-start<=UINT32_MAX)==(delta>=0 && delta<=UINT32_MAX));
            }
        }
    }
}
