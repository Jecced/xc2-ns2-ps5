// SPDX-License-Identifier: GPL-3.0-or-later
#include "nx_restore.hpp"
#include <cassert>
#include <csignal>
#include <cstdio>
#include <sys/wait.h>
#include <unistd.h>
extern "C" uint64_t xc_pacia(uint64_t,uint64_t);
extern "C" uint64_t xc_pacibsp(uint64_t,uint64_t);
int main() {
    using namespace xc::compiler::unwind;
    Cfi cfi;
    cfi.rows.resize(3);
    cfi.moves={{1,1,30},{1,30,1}};
    assert(!restorable(cfi));
    cfi.flags={{false,false},{true,true},{true,false}};
    assert(restorable(cfi));
    auto rows=cfi.rows.data();
    uint64_t source[31]{},dest[31]{};
    constexpr uint64_t pc=0x7100001000,sp=0x7abab0000;
    source[1]=xc_pacibsp(pc,sp);
    source[30]=pc+8;
    dest[30]=pc-4;
    assert(restore(cfi,rows,0,sp,source,dest) && dest[30]==pc-4);
    assert(restore(cfi,rows,1,sp,source,dest) && dest[30]==pc && dest[1]==pc+8);
    dest[30]=xc_pacia(pc+12,sp);
    assert(restore(cfi,rows,2,sp,source,dest) && dest[30]==pc+12);
    assert(!restore(cfi,rows,3,sp,source,dest));
    assert(!restore(cfi,rows+1,0,sp,source,dest));
    dest[30]=pc+1;
    assert(!restore(cfi,rows,0,sp,source,dest));
    const auto pid=fork();
    assert(pid>=0);
    if(!pid) {
        source[1]^=(1ULL<<55);
        restore(cfi,rows,1,sp,source,dest);
        _exit(10);
    }
    int status=0;
    assert(waitpid(pid,&status,0)==pid && WIFSIGNALED(status) && WTERMSIG(status)==SIGABRT);
    cfi.moves.push_back({2,64,30});
    assert(!restorable(cfi));
    std::puts("异常帧、寄存器快照和返回地址校验通过");
}
