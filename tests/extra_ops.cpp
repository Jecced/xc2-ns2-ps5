// SPDX-License-Identifier: GPL-3.0-or-later
#include "extra_ops.hpp"
#include <cassert>
#include <cstdio>
int main() {
    using xc::compiler::extraOp;
    assert(extraOp(0xd503201f,0).empty());
    assert(extraOp(0x48207c00,0).empty());
    assert(extraOp(0xf8204000,0).empty());
    puts(R"(
#include <stdint.h>
#include <assert.h>
#include <stdlib.h>
typedef struct {uint64_t x[32],sp; __uint128_t v[32];} Cpu;
static void rt_udf(Cpu* c,uint64_t pc){(void)c;(void)pc;abort();}
#ifdef XC_HOST_THREADS
#include <pthread.h>
static uint64_t counter;
static void* add_loop(void* arg){
    Cpu regs={0},*c=&regs;
    c->x[11]=1;
    for(unsigned i=0;i<50000;i++) {
        c->x[10]=(uintptr_t)arg;
)");
    puts(extraOp(0xf8eb014a,0x100).c_str());
    puts(R"(
        assert(c->x[10]<200000);
    }
    return NULL;
}
#endif
int main(void){
#ifdef XC_HOST_THREADS
pthread_t th[4];
for(int i=0;i<4;i++) assert(!pthread_create(&th[i],NULL,add_loop,&counter));
for(int i=0;i<4;i++) assert(!pthread_join(th[i],NULL));
assert(counter==200000);
#endif
Cpu store={0},*c=&store;
uint64_t mem=99;
uint32_t val=37;
uint16_t h=65535;
uint8_t b=245;
c->x[10]=(uintptr_t)&mem;c->x[11]=9;
)");
    auto op=[](unsigned w) {
        auto code=extraOp(w,0x100);
        assert(!code.empty());
        puts(code.c_str());
    };
    op(0xf8eb014a);
    puts("assert(mem==108 && c->x[10]==99); c->x[10]=(uintptr_t)&val;c->x[11]=37;c->x[9]=42;");
    op(0x88ebfd49);
    puts("assert(val==42 && c->x[11]==37);c->x[9]=60;");
    op(0x88ebfd49);
    puts("assert(val==42 && c->x[11]==42);c->x[8]=(uintptr_t)&b;");
    op(0x38bfc108);
    puts("assert(c->x[8]==245);c->x[8]=(uintptr_t)&b;c->x[1]=257;");
    op(0x38e18100);
    puts("assert(c->x[0]==245 && b==1);c->sp=(uintptr_t)&h;");
    op(0x78bfc3ea);
    puts("assert(c->x[10]==65535);c->x[10]=(uintptr_t)&h;c->x[12]=2;");
    op(0x78ec014a);
    puts("assert(h==1 && c->x[10]==65535);c->x[8]=(uintptr_t)&mem;c->x[9]=12;");
    op(0xf8691108);
    puts("assert(c->x[8]==108 && mem==96);c->x[8]=(uintptr_t)&mem;");
    op(0xf83f3108);
    puts("assert(c->x[8]==96 && mem==96);c->v[2]=0x7e01;");
    op(0x6ef8f842);
    puts("assert((uint64_t)c->v[2]==0x800080008000fe01ull && c->v[2]>>64==0x8000800080008000ull);c->v[9]=c->v[2];");
    op(0x2ef8f925);
    puts("assert(c->v[5]==0x7e01);return 0;}");
}
