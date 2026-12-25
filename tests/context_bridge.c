// SPDX-License-Identifier: GPL-3.0-or-later
// 独立合成测试，故意让宿主在回调期间修改寄存器，并再次进入内层调用。
#include "xc_cpu_decl.h"
#include <nxrecomp/ctx.h>
#include <assert.h>
#include <stdlib.h>
#include <setjmp.h>

extern void xc_enter_cpu(Ctx*,uint64_t,GuestFn);
static jmp_buf caught;
static Ctx state;
static void nested(Cpu* g) {
    assert(g->x[0]==4 && g->sp==123 && g->pc==0x400);
    g->x[30]=77;
    g->nzcv^=0xf0000000;
    g->v[31]^=17;
}
void call_indirect(Ctx* c,uint64_t addr) {
    assert(c==&state && addr==0x400);
    xc_enter_cpu(c,addr,nested);
}
void guest_svc(Ctx* c,uint32_t n) {
    assert(n==12 && c->x[0]==3 && c->x[31]==123 && c->fpcr==15);
    assert(c->tpidr==9 && c->tpidrro==11 && c->ex_addr==8176);
    c->x[0]++;
    c->v[31].d[1]=0x1234;
    c->ex_addr=~0ull;
    c->fpsr=24;
}
void guest_trap(const char* what,uint64_t pc) {
    assert(what && pc==0x414 && state.x[1]==48);
    longjmp(caught,1);
}
static void outer(Cpu* g) {
    assert(g->pc==0x300 && g->sp==122 && g->tpidrro==11);
    g->sp++;
    g->x[0]=3; g->fpcr=15;
    rt_svc(g,12,0x310);
    assert(g->fpsr==24 && g->excl_addr==~0ull);
    g->pc=0x400;
    rt_dispatch(g);
    assert(g->x[30]==77 && (uint64_t)(g->v[31]>>64)==0x1234);
}
static void fault(Cpu* g) {
    g->x[1]=48;
    rt_udf(g,0x414);
}
int main(void) {
    for(unsigned flags=0;flags<16;flags++) {
        state=(Ctx){0};
        state.tpidrro=11; state.tpidr=9; state.x[31]=122;
        state.ex_addr=8176; state.ex_val_hi=65; state.import_from=0x220;
        set_nzcv(&state,flags);
        xc_enter_cpu(&state,0x300,outer);
        assert(get_nzcv(&state)==((uint64_t)(flags^15)<<28));
        assert(state.v[31].d[0]==17 && state.x[31]==123 && state.x[30]==77);
        assert(state.ex_val_hi==65 && state.import_from==0x220);
    }
    if(!setjmp(caught)) {xc_enter_cpu(&state,0x410,fault);return 1;}
    return 0;
}
