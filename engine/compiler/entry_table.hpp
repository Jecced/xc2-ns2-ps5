// SPDX-License-Identifier: GPL-3.0-or-later
// 将外层 FnEntry(Ctx*) 与转换器的内部 GuestFn(Cpu*) 分开，禁止强转函数指针。
#pragma once
#include <charconv>
#include <cstdint>
#include <span>
#include <stdexcept>
#include <string>

namespace xc::compiler {
inline std::string entry_table(unsigned module,std::span<const uint64_t> entries) {
    if(module>=7 || entries.empty() || entries.size()>65536)
        throw std::invalid_argument("invalid entry count");
    std::string source="extern void xc_enter_cpu(Ctx*,uint64_t,GuestFn);\n";
    std::string table="const FnEntry xc_entries_"+std::to_string(module)+"[]={\n";
    uint64_t last=0;
    for(auto address:entries) {
        if(address<=last || (address&3))
            throw std::invalid_argument("invalid function order or alignment");
        last=address;
        char digits[16];
        auto [p,error]=std::to_chars(digits,digits+sizeof digits,address,16);
        if(error!=std::errc{}) throw std::runtime_error("entry address");
        const std::string hex(digits,p);
        source+="extern void f_"+hex+"(Cpu*);\n";
        source+="static void xc_fn_"+hex+"(Ctx* c){xc_enter_cpu(c,0x"+hex+"ull,f_"+hex+");}\n";
        table+="{0x"+hex+"ull,xc_fn_"+hex+"},\n";
    }
    return source+table+"};\n";
}
// 进程内编译器没有文件系统头文件。只声明 ABI 3 的不透明类型和表项，
// 函数体由单独的翻译单元提供。调用者必须在注册前核对每个目标定义。
inline std::string entry_unit(unsigned module,std::span<const uint64_t> entries) {
    return "typedef __UINT64_TYPE__ uint64_t;\n"
           "typedef struct Ctx Ctx;\n"
           "typedef struct Cpu Cpu;\n"
           "typedef void (*GuestFn)(Cpu*);\n"
           "typedef struct {uint64_t addr;void (*fn)(Ctx*);} FnEntry;\n"
           "_Static_assert(sizeof(FnEntry)==16 && __builtin_offsetof(FnEntry,fn)==8,\"bad FnEntry\");\n"
           +entry_table(module,entries);
}
}
