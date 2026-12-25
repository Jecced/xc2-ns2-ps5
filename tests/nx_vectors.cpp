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
    alignas(16) uint32_t seq[16]={1,2,3,4,5,6,7,8};
    c->x[0]=uintptr_t(seq);
    op_16(c);
    assert(c->x[0]==uintptr_t(seq+8) && c->v[31].w[3]==7 && c->v[0].w[2]==6);
    op_17(c); op_18(c);
    for(unsigned i=0;i<8;i++) assert(seq[i+8]==i+1);
    for(unsigned i=0;i<4;i++) assert(c->v[2].w[i]==1 && c->v[3].w[i]==2 && c->v[4].w[i]==3);
    op_19(c);
    assert(c->v[1].h[5]==1 && c->x[0]==uintptr_t(seq+8)+2);
    c->x[1]=7; c->x[2]=65; c->x[3]=11;
    op_20(c); op_22(c);
    assert(c->x[0]==466 && c->x[5]==0x8000000000000003ULL);
    c->x[1]=0x80000000; c->x[2]=UINT32_MAX;
    op_21(c);
    assert(c->x[4]==0x80000000);
    c->x[2]=0;
    op_21(c);
    assert(!c->x[4]);
    c->C=1; c->x[1]=UINT64_MAX; c->x[2]=0;
    op_23(c);
    assert(!c->x[6] && get_nzcv(c)==0x60000000);
    op_24(c); op_25(c);
    assert(c->x[7]==UINT64_MAX && get_nzcv(c)==0x90000000);
    c->v[1].d[1]=UINT64_MAX;
    c->v[4].d[0]=0;
    op_26(c); op_27(c); op_28(c); op_29(c); op_30(c); op_31(c);
    assert(c->v[1].d[1]==0 && c->v[2].f[0]==3.75f && c->v[3].d[0]==(1ULL<<63));
    assert(c->x[5]==3 && c->v[6].f[0]==0.75f && c->v[7].f[0]==2.5f);
    op_32(c); op_33(c); op_34(c); op_35(c); op_36(c); op_37(c); op_38(c);
    for(unsigned i=0;i<4;i++) {
        assert(c->v[2].w[i]==14 && c->v[4].f[i]==4.5f);
        assert(c->v[5].w[i]==(i<2?7u:14u));
    }
    c->ex_addr=17; c->x[1]=0x90000000;
    op_39(c); op_40(c); op_41(c); op_42(c);
    assert(c->ex_addr==UINT64_MAX && c->x[3]==0x90000000);
}
