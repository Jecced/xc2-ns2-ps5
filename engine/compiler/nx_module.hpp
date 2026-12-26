// SPDX-License-Identifier: GPL-3.0-or-later
// 模块持有自己的符号名、登记表和异常信息。可执行代码由外部链接器持有，必须比模块长寿。
#pragma once
#include "nx_registry.hpp"
#include "nx_landing.hpp"
namespace xc::compiler::nx {
struct LinkedTables {
    uint32_t abi;
    std::span<const FnEntry> functions;
    std::span<const NxResume> resume;
};

inline const boot::Profile& verified_profile(unsigned index,const LinkedTables& code) {
    unwind::check(code.abi==registryAbi && index<std::size(boot::profiles),"invalid native module ABI");
    return boot::profiles[index];
}

class BoundModule {
    struct Symbol {
        string name;
        uint64_t type,shndx,value;
        bool defined() const {return shndx!=0;}
    };
    const boot::Profile& spec;
    unwind::ExceptionTable exceptions;
    NxEh eh;
    std::vector<Symbol> symbols;
    std::vector<FnEntry> functions;
    std::vector<NxResume> resume;
    boot::Module module;
public:
    BoundModule(const BoundModule&)=delete;
    BoundModule& operator=(const BoundModule&)=delete;
    // resolve 必须返回当前链接映像中对应名称的可执行符号地址。只比较地址，不执行。
    template<class Image,class Resolve>
    BoundModule(unsigned index,const Image& image,const LinkedTables& code,Resolve resolve)
        :spec(verified_profile(index,code)),exceptions(image,spec.base),eh(exceptions.view()) {
        using unwind::check;
        const auto ranges=boundaries(image,index);
        const auto base=spec.base;
        unwind::LandingPlan plan(image,base,unwind::native_slots(image,base),eh);
        check(!ranges.empty() && ranges.size()<=65536 && ranges.size()==code.functions.size() &&
              plan.owner.size()<=65536 && plan.owner.size()==code.resume.size(),"native table extent");
        functions.assign(code.functions.begin(),code.functions.end());
        if(!code.resume.empty()) resume.assign(code.resume.begin(),code.resume.end());
        size_t pos=0;
        for(auto [lo,hi]:ranges) {
            const auto& row=functions[pos++];
            check(hi>lo && hi<=image.h.size[0] && !((hi|lo)&3) && row.addr==base+lo && row.fn &&
                  uintptr_t(row.fn)==resolve("f_"+hex_digits(row.addr)),"native function mismatch");
        }
        pos=0;
        for(auto [pad,entry]:plan.owner) {
            const auto& row=resume[pos++];
            const auto owner=ranges.find(entry-base);
            check(owner!=ranges.end() && pad>=entry && pad-base<owner->second && !(pad&3) &&
                  row.pad==pad && row.fn && uintptr_t(row.fn)==resolve("u_"+hex_digits(entry)),
                  "native resume mismatch");
        }
        check(!image.syms.empty() && image.syms.size()<(1u<<20),"native symbol count");
        symbols.reserve(image.syms.size());
        for(const auto& s:image.syms) {
            check(s.name.find('\0')==string::npos,"embedded null in symbol");
            symbols.push_back({s.name,s.info&15u,s.shndx,s.value});
        }
        const NxModule nx={spec.name,index,base,base+image.h.size[0],functions.data(),int(functions.size()),
                           nullptr,int(symbols.size()),resume.empty()?nullptr:resume.data(),int(resume.size()),
                           eh.nfdes?&eh:nullptr};
        check(module.bind(nx,symbols),"native symbol binding");
    }
    const NxModule& view() const & {return module.nx;}
    const NxModule& view() const && = delete;
    const unwind::Cfi& cfi() const & {return exceptions.cfi();}
    const unwind::Cfi& cfi() const && = delete;
};
}
