// SPDX-License-Identifier: GPL-3.0-or-later
#include "nx_tail.hpp"
#include <cassert>
#include <vector>
int main() {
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
