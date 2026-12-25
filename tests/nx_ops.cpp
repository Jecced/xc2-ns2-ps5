// SPDX-License-Identifier: GPL-3.0-or-later
#include "nx_memory.hpp"
#include <cstdio>
int main() {
    unsigned long long pc;
    unsigned w;
    while(true) {
        int n=std::scanf("%llx %x",&pc,&w);
        if(n==EOF && std::feof(stdin)) return 0;
        if(n!=2) return 2;
        auto result=xc::compiler::nx::memory(w,pc);
        if(std::puts(result.c_str())<0) return 3;
    }
}
