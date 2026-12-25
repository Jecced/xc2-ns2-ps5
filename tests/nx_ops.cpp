// SPDX-License-Identifier: GPL-3.0-or-later
#include "nx_decode.hpp"
#include <cstdio>
int main() {
    unsigned long long pc;
    unsigned w;
    while(true) {
        int n=std::scanf("%llx %x",&pc,&w);
        if(n==EOF && std::feof(stdin)) return 0;
        if(n!=2) return 2;
        xc::compiler::nx::Flow flow{0,UINT64_MAX};
        auto result=xc::compiler::nx::decode(w,pc,flow);
        if(std::puts(result.c_str())<0) return 3;
    }
}
