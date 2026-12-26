// SPDX-License-Identifier: GPL-3.0-or-later
// 用自制虚拟内存表检查零标签写入。测试不解引用被探测的来宾地址。
#include <nxrt/memory.h>
#include <nxrecomp/ctx.h>
#include <cassert>
#include <cstdlib>
extern "C" void xc_stg(uint64_t);
namespace nxrt::mem {
static VmInfo block;
static bool mapped;
static int heap;
static unsigned reads;
VmInfo vm_query(uint64_t){++reads;return block;}
bool is_mapped(uint64_t,uint64_t size){assert(size==16);return mapped;}
int heap_rw_pages(uint64_t,uint64_t size){assert(size==16);return heap;}
}
extern "C" void guest_trap(const char*,uint64_t address) {throw address;}
static void rejects(uint64_t value) {
    try {xc_stg(value);}
    catch(uint64_t address) {assert(address==value);return;}
    std::abort();
}
int main() {
    using namespace nxrt::mem;
    block={0x1000,0x1000,kMemHeap,3};
    mapped=true;
    heap=1;
    rejects(0);
    rejects(0x1001);
    rejects((1ULL<<56)|0x1000);
    rejects(1ULL<<39);
    assert(!reads);
    xc_stg(0x1000);
    xc_stg(0x1ff0);
    rejects(0x2000);
    rejects(0xff0);
    heap=0;
    rejects(0x1000);
    heap=-1;
    block.state=kMemStack;
    xc_stg(0x1000);
    mapped=false;
    rejects(0x1000);
    mapped=true;
    block.perm=1;
    rejects(0x1000);
    block.perm=3;
    block.state=kMemFree;
    rejects(0x1000);
    block.state=kMemInaccessible;
    rejects(0x1000);
    block.state=kMemStack;
    block.size=15;
    rejects(0x1000);
}
