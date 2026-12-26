// SPDX-License-Identifier: GPL-3.0-or-later
// 只在主机上执行自制合成函数。模拟抛出和恢复的宿主边界，不执行游戏函数。
#include <nxrecomp/ctx.h>
#include <cassert>
struct Raised {};
struct Invalid {};
static void raise_test() {throw Raised{};}
extern "C" void guest_trap(const char*,uint64_t) {throw Invalid{};}
extern "C" void nx_catch_call(Ctx* c,void (*body)(Ctx*,uint64_t)) {
    try {body(c,0);}
    catch(const Raised&) {body(c,0x1004);}
}
#include "generated_resume.inc"
int main() {
    Ctx ctx{};
    f_1000(&ctx); assert(ctx.x[1]==1);
    ctx.x[0]=1;
    f_1000(&ctx); assert(ctx.x[1]==2);
    u_1000(&ctx,0x1008); assert(ctx.x[1]==3);
    f_1010(&ctx); assert(ctx.x[1]==4);
    u_1010(&ctx,0x1014); assert(ctx.x[1]==5);
    try {u_1000(&ctx,0x1014);return 1;} catch(const Invalid&) {}
    assert(ctx.x[1]==5);
}
