// SPDX-License-Identifier: GPL-3.0-or-later
// Ctx 路径直接引用生成函数。表中列出所有必需符号，缺失定义不得以空指针注册。
#pragma once
#include "module_bind.hpp"
#include "nx_flow.hpp"
#include <map>
#include <stdexcept>
namespace xc::compiler::nx {
using AddressMap=std::map<uint64_t,uint64_t>;
inline constexpr unsigned registryAbi=3;
static_assert(NXRECOMP_ABI_VERSION==registryAbi);
inline string registry(unsigned index,uint64_t size,const AddressMap& ranges,const AddressMap& pads) {
    if(index>=std::size(boot::profiles) || !size || size>128*1024*1024 || (size&3) ||
       ranges.empty() || ranges.size()>65536 || pads.size()>65536)
        throw std::invalid_argument("invalid module index or extent");
    const uint64_t base=boot::profiles[index].base;
    const auto suffix=to_string(index);
    string code="extern \"C\" const uint32_t xc_native_abi_"+suffix+"="+to_string(registryAbi)+";\n";
    string functions="extern \"C\" const FnEntry xc_native_fns_"+suffix+"[]={\n";
    for(auto [lo,hi]:ranges) {
        if(lo>=hi || hi>size || ((lo|hi)&3)) throw std::invalid_argument("invalid function range");
        auto id=hex_digits(base+lo);
        code+="extern \"C\" void f_"+id+"(Ctx*);\n";
        functions+="  { 0x"+id+"ULL, f_"+id+" },\n";
    }
    code+=functions+"};\n";
    if(pads.empty()) return code;
    string resumes="extern \"C\" const NxResume xc_native_resume_"+suffix+"[]={\n";
    for(auto [pad,entry]:pads) {
        auto owner=ranges.find(entry-base);
        if(owner==ranges.end() || pad<entry || pad-base>=owner->second || (pad&3))
            throw std::invalid_argument("invalid resume owner");
        auto id=hex_digits(entry);
        code+="extern \"C\" void u_"+id+"(Ctx*,uint64_t);\n";
        resumes+="  { "+literal(pad)+", u_"+id+" },\n";
    }
    return code+resumes+"};\n";
}
}
