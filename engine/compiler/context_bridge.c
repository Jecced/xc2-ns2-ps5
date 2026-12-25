// SPDX-License-Identifier: GPL-3.0-or-later
// 二者的寄存器排列并不兼容。转换器每次进入一个外层调用都持有独立状态。
#include "xc_cpu_decl.h"
#include <nxrecomp/ctx.h>
#include <stdlib.h>

_Static_assert(NXRECOMP_ABI_VERSION==3, "unsupported nxrecomp ABI");
_Static_assert(sizeof(FnEntry)==16 && offsetof(FnEntry,addr)==0 && offsetof(FnEntry,fn)==8,
               "unexpected entry layout");
_Static_assert(_Generic(((FnEntry*)0)->fn, void (*)(Ctx*):1, default:0), "unexpected entry type");
_Static_assert(sizeof(((Cpu*)0)->v)==sizeof(((Ctx*)0)->v), "incompatible vectors");

typedef struct {
    Cpu cpu;
    Ctx* owner;
} Invocation;

static void restore(Invocation* frame) {
    Cpu* g=&frame->cpu;
    const Ctx* c=frame->owner;
    memcpy(g->x,c->x,31*sizeof(uint64_t));
    g->sp=c->x[31];
    memcpy(g->v,c->v,sizeof(g->v));
    g->nzcv=get_nzcv(c);
    g->tpidr=c->tpidr;
    g->tpidrro=c->tpidrro;
    g->fpcr=c->fpcr;
    g->fpsr=c->fpsr;
    g->excl_addr=c->ex_addr;
    g->excl_val=c->ex_val;
}

static Ctx* publish(Cpu* g) {
    Ctx* c=((Invocation*)g)->owner;
    memcpy(c->x,g->x,31*sizeof(uint64_t));
    c->x[31]=g->sp;
    memcpy(c->v,g->v,sizeof(g->v));
    set_nzcv(c,(int)(g->nzcv>>28)&15);
    c->tpidr=g->tpidr;
    c->fpcr=g->fpcr;
    c->fpsr=g->fpsr;
    c->ex_addr=g->excl_addr;
    c->ex_val=g->excl_val;
    return c;
}

void xc_enter_cpu(Ctx* c,uint64_t address,GuestFn fn) {
    Invocation frame={0};
    frame.owner=c;
    frame.cpu.pc=address;
    c->fn=address;
    restore(&frame);
    fn(&frame.cpu);
    publish(&frame.cpu);
}

void rt_dispatch(Cpu* g) {
    call_indirect(publish(g),g->pc);
    restore((Invocation*)g);
}

void rt_svc(Cpu* g,uint32_t imm,uint64_t pc) {
    g->pc=pc;
    guest_svc(publish(g),imm);
    restore((Invocation*)g);
}

void rt_udf(Cpu* g,uint64_t pc) {
    publish(g);
    guest_trap("untranslated instruction",pc);
    abort();
}

void rt_brk(Cpu* g,uint32_t imm,uint64_t pc) {
    (void)imm;
    publish(g);
    guest_trap("BRK",pc);
    abort();
}
