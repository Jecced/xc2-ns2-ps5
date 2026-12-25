// SPDX-License-Identifier: GPL-3.0-or-later
#include <nxrecomp/cxx.h>
#include "vectors.cpp"
#include <cassert>
static unsigned failures;
extern "C" void stx_diag(Ctx*,uint64_t,uint64_t,uint64_t,uint64_t,int) { ++failures; }
int main() {
    Ctx state{};
    auto* c=&state;
    alignas(16) uint64_t data[16]{};
    auto base=uintptr_t(data+2);
    c->x[0]=base;
    c->x[1]=0x1234567887654321ULL;
    op_0(c);
    assert(c->x[0]==base+8 && data[3]==c->x[1]);
    op_1(c);
    assert(c->x[2]==c->x[1] && c->x[0]==base);
    data[2]=0x8000;
    op_2(c); op_3(c);
    assert(c->x[3]==UINT64_MAX-127 && c->x[4]==0xffffff80);
    c->x[2]=17;
    op_4(c); op_5(c);
    assert(data[4]==c->x[5] && data[5]==17 && c->x[6]==17 && c->x[5]==c->x[1]);
    c->v[1].d[0]=89;
    c->v[1].d[1]=123;
    op_6(c); op_7(c);
    assert(data[6]==89 && data[7]==123 && c->v[2].d[0]==89 && c->v[2].d[1]==123);
    data[1]=UINT64_MAX;
    c->x[8]=0xffffffffu;
    op_8(c); op_9(c);
    assert(c->x[7]==UINT64_MAX && data[1]==0xffffffffu);
    c->x[1]=7;
    op_10(c);
    assert(c->x[9]==0x8000);
    data[2]=9;
    op_11(c);
    assert(failures==1 && c->x[10]==1 && data[2]==9);
    op_10(c); op_11(c);
    assert(c->x[10]==0 && data[2]==7);
    op_12(c);
    assert(c->x[11]==7 && data[2]==14);
    c->x[12]=13;
    op_13(c);
    assert(c->x[12]==14 && data[2]==14);
    op_13(c);
    assert(data[2]==7);
    op_14(c);
    assert(c->x[13]==data[2] && c->x[14]==data[3]);
    ++data[3];
    op_15(c);
    assert(c->x[15]==1);
    op_14(c); op_15(c);
    assert(!c->x[15] && data[2]==7 && data[3]==17);
}
