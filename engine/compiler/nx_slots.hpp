// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "nx_unwind.hpp"
#include "nx_memory.hpp"
#include <optional>
namespace xc::compiler::unwind {
using U=uint64_t;
// 只折叠已登记的 AArch64 跳转槽，逐条核实取址、加载、加偏移及间接分支。
template<class Module>
std::map<U,U> native_slots(const Module& image,U base) {
    std::map<U,U> slots;
    for(const auto& r:image.relocs) {
        if(r.type!=1026) continue;
        const auto slot=r.off<base?base+r.off:r.off;
        check(r.sym<image.syms.size() && r.sym<(1u<<20) && !(slot&7) && !r.add,"invalid import slot");
        check(slots.emplace(slot,r.sym).second,"duplicate import slot");
    }
    return slots;
}
template<class Module>
std::optional<U> native_stub(const Module& image,const std::map<U,U>& slots,U base,U start,U end) {
    if(end-start<16 || slots.empty()) return {};
    auto adr=image.u32(start);
    if((adr&0x9f00001f)!=0x90000010) return {};
    auto load=image.u32(start+4);
    if((load&0xffc003ff)!=0xf9400211 || image.u32(start+12)!=0xd61f0220) return {};
    const U offset=((load>>10)&4095u)*8;
    if(offset>=4096 || image.u32(start+8)!=(0x91000210u|(offset<<10))) return {};
    const auto pages=xc::compiler::nx::signed_field((((adr>>5)&0x7ffffu)<<2)|((adr>>29)&3),21);
    auto slot=slots.find(((base+start)&~U{4095})+U(pages)*4096+offset);
    if(slot==slots.end()) return {};
    return slot->second;
}
}
