// SPDX-License-Identifier: GPL-3.0-or-later
#include <nxrecomp/ctx.h>
#include "vectors.cpp"
#include <cassert>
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
}
