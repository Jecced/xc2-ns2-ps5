// SPDX-License-Identifier: GPL-3.0-or-later
#include "nx_tail.hpp"
#include <cassert>
#include <vector>
int main() {
    using xc::compiler::nx::guarded_call;
    using xc::compiler::nx::rtld_hook_tail;
    static_assert(rtld_hook_tail(3,0x1470,0x1474,0x54000040,true));
    static_assert(!rtld_hook_tail(3,0x1470,0x1474,0x54000040,false));
    static_assert(!rtld_hook_tail(0,0x1470,0x1474,0x54000040,true));
    static_assert(!rtld_hook_tail(3,0x1470,0x1478,0x54000040,true));
    static_assert(!rtld_hook_tail(3,0x1470,0x1474,0x54000041,true));
    static_assert(guarded_call(0x94000002) && guarded_call(0x97ffffff) && guarded_call(0xd63f0100));
    static_assert(!guarded_call(0xd63f03e0) && !guarded_call(0xd61f0100) && !guarded_call(0xd65f0fff));
    static_assert(!guarded_call(0x54000040) && !guarded_call(0x14000002) && !guarded_call(0xd503201f));
    auto tail=[](std::vector<uint32_t> words,unsigned reg,int target=-1){
        return xc::compiler::nx::tail_call(0,words.size()*4,reg,
            [&](uint64_t at){return words.at(at/4);},[&](uint64_t at){return int(at)==target;});
    };
    assert(tail({},0) && !tail({},8) && !tail({},30));
    assert(tail({0xf9400008},8));
    assert(tail({0xf9400008,0xaa0803e9},9));
    assert(!tail({0xf9400008,0xaa0803e9},9,4));
    assert(!tail({0xf94003e8},8));
    assert(!tail({0xf94003a8},8));
    assert(!tail({0xf9400008,0x91000508},8));
    assert(!tail({0xf9400008,0x14000001},8));
    assert(!tail({0xf9400008,0xd503201f},8,8));
    assert(!tail(std::vector<uint32_t>(33,0xd503201f),0));
}
