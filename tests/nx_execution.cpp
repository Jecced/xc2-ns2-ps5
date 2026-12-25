// SPDX-License-Identifier: GPL-3.0-or-later
// 仅执行 nx_integer.py 中的合成用例，独立核对寄存器及 NZCV，避免只比较两份输出文本。
#include <nxrecomp/ctx.h>
#include "cases.cpp"
#include <cassert>
int main() {
    Ctx state{};
    state.x[31]=0x100;
    state.x[0]=0x1234ffffffffULL;
    integer_0(&state);
    integer_1(&state);
    assert(state.x[31]==0x110 && state.x[0]==0x1234ffffffffULL && get_nzcv(&state)==0x60000000);
    state.x[0]=0x7fffffff;
    integer_1(&state);
    assert(get_nzcv(&state)==0x90000000);
    state.x[0]=0x100000000ULL;
    integer_2(&state);
    assert(state.x[0]==0xffffffff && get_nzcv(&state)==0x90000000);
    integer_3(&state);
    assert(get_nzcv(&state)==0x80000000 && state.x[31]==0x110);
    integer_4(&state);
    assert(state.x[0]==0xffffffffffffd000ULL);
    integer_5(&state);
    assert(state.x[0]==0x1230);
    integer_6(&state);
    assert(state.x[31]==0x110);
    state.x[1]=0x80000001;
    integer_7(&state);
    assert(state.x[1]==0xffff000080000001ULL);
    integer_8(&state);
    assert(state.x[0]==2);
    state.x[0]=0x8000000000000003ULL;
    integer_9(&state);
    assert(state.x[2]==0xc000000000000001ULL);
    state.x[3]=0x12f4;
    integer_10(&state);
    assert(state.x[3]==0x12f3);
    integer_11(&state);
    assert(state.x[0]==state.x[1]);
    state.x[1]=5;
    state.x[2]=0xffffffff;
    integer_12(&state);
    assert(state.x[0]==3);
    integer_13(&state);
    assert(state.x[31]==0x110);
    state.x[1]=0x123;
    state.x[2]=0x10;
    integer_14(&state);
    assert(state.x[0]==0x133);
    integer_15(&state);
    assert(state.x[2]==(0x123 & 0x91));
    integer_16(&state);
    assert(get_nzcv(&state)==0 && state.x[31]==0x110);
    integer_17(&state);
    assert(state.x[0]==0x23);
}
