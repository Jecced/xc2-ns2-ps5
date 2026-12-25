// SPDX-License-Identifier: GPL-3.0-or-later
#include "nx_atomic.hpp"
#include "nx_vector_io.hpp"
#include "nx_register.hpp"
#include "nx_float.hpp"
#include "nx_simd.hpp"
#include <cstdio>
int main() {
    unsigned long long pc;
    unsigned w;
    while(true) {
        int n=std::scanf("%llx %x",&pc,&w);
        if(n==EOF && std::feof(stdin)) return 0;
        if(n!=2) return 2;
        auto result=xc::compiler::nx::memory(w,pc);
        if(result.empty()) result=xc::compiler::nx::atomic_memory(w);
        if(result.empty()) result=xc::compiler::nx::vector_io(w);
        if(result.empty()) result=xc::compiler::nx::data_register(w);
        if(result.empty()) result=xc::compiler::nx::scalar_fp(w);
        if(result.empty()) result=xc::compiler::nx::vector_op(w);
        if(std::puts(result.c_str())<0) return 3;
    }
}
