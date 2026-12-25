// SPDX-License-Identifier: GPL-3.0-or-later
#include "nx_integer.hpp"
#include <cassert>
#include <cstdio>
using xc::compiler::nx::integer;
int main() {
    // 空串表示不支持，不得吞掉未实现的编码。
    for(auto invalid:{0u,0x91000000u|(1u<<23),0x52c00000u,0x12400000u,
                      0x1200fc00u,0x0bc00000u,0x8b205400u,0x13808000u})
        assert(integer(invalid,0).empty());
    unsigned long long pc;
    unsigned word;
    while(true) {
        int n=std::scanf("%llx %x",&pc,&word);
        if(n==EOF && std::feof(stdin)) return 0;
        if(n!=2) return 2;
        auto text=integer(word,pc);
        if(std::puts(text.c_str())<0) return 3;
    }
}
