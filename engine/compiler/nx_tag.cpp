// SPDX-License-Identifier: GPL-3.0-or-later
// 当前引擎只映射无标签来宾内存。STG 单粒度、零标签写入仍需检查对齐和写权限，
// 不写入普通数据。拒绝所有带标签地址及未登记的映射。
#include <nxrt/memory.h>
#include <nxrecomp/ctx.h>
#include <cstdlib>
namespace {
bool accessible(uint64_t address) {
    using namespace nxrt::mem;
    constexpr uint64_t bytes=16;
    if(!address || (address&(bytes-1)) || address>=(1ULL<<39)) return false;
    const auto block=vm_query(address);
    if(block.state==kMemFree || block.state==kMemInaccessible || !(block.perm&2) ||
       block.size<bytes || block.addr>address || address-block.addr>block.size-bytes) return false;
    if(!is_mapped(address,bytes)) return false;
    return heap_rw_pages(address,bytes)!=0;
}
}
extern "C" void xc_stg(uint64_t address) {
    if(accessible(address)) return;
    guest_trap("invalid allocation tag store",address);
    std::abort();
}
