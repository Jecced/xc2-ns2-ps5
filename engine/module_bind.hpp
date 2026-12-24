// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <nxrecomp/ctx.h>
#include <array>
#include <vector>
#include <cstring>

namespace xc::boot {
// 模块序号使用 nxrecomp 的导入序号，与加载顺序不同。
struct Profile { const char* name; const char* build; uint64_t base; };
constexpr Profile profiles[]={
    {"main","8bef68ed1eebc24bf7278040e63b83f6e417e2e2",0x7100000000},
    {"sdk","41d4de4a3b78214ad20c896960df0e5ea0ed595f",0x7500000000},
    {"subsdk0","593524e167fecd3c7a42a184c9da3963b207f7c4",0x7600000000},
    {"rtld","d7a368b573ce3def3c8ef1adebe16d91dc45608f",0x7700000000},
    {"subsdk1","e07db55579b1943e3cd867967ed9a05a309bf2cd",0x7640000000},
    {"subsdk2","9a28f421c8e4e9fda325fdcd963c93f9aa05e12b",0x7680000000},
    {"subsdk3","07e685d1c23a77a389fd205288ae904c34e059a0",0x76c0000000}
};
inline bool compatible(unsigned index,const std::vector<uint8_t>& file) {
    if (index>=std::size(profiles) || file.size()<256 || std::memcmp(file.data(),"NSO0",4)) return false;
    constexpr char hex[]="0123456789abcdef";
    auto id=profiles[index].build;
    for(unsigned i=0;i<20;i++) {
        unsigned b=file[64+i];
        if(hex[b>>4]!=id[2*i] || hex[b&15]!=id[2*i+1]) return false;
    }
    return true;
}
struct Module {
    NxModule nx{};
    std::vector<DynSym> table;
    // 符号名归映射后的 Module 所有，和 nxmodule_register 的 image 同寿命。
    template<class Symbols>
    bool bind(const NxModule& code,const Symbols& symbols) {
        if (nx.name || code.index>=std::size(profiles) || !code.name || !code.fns || code.nfns<1 ||
            code.nsyms<1 || size_t(code.nsyms)!=symbols.size() || code.text_end<=code.base) return false;
        const auto& spec=profiles[code.index];
        if(std::strcmp(code.name,spec.name) || code.base!=spec.base) return false;
        table.resize(symbols.size());
        for(size_t i=0;i<table.size();++i) {
            const auto& s=symbols[i];
            uint64_t addr=s.defined()?s.value:0;
            // ABI 3 保留 TLS 偏移和绝对符号，普通定义才加装载基址。
            if(s.defined() && s.type!=6 && s.shndx!=0xfff1) {
                if(addr>UINT64_MAX-spec.base) return false;
                addr+=spec.base;
            }
            table[i]={s.name.c_str(),addr,int(s.defined())};
            // 与过渡期静态库并用时逐项对照，拒绝混版。
            if(code.syms) {
                const auto& old=code.syms[i];
                if(old.value!=addr || old.defined!=table[i].defined || !old.name ||
                   std::strcmp(old.name,table[i].name)) return false;
            }
        }
        nx=code;
        nx.syms=table.data();
        return true;
    }
};
}
