// SPDX-License-Identifier: GPL-3.0-or-later
// 限定为已验证的增强版 3.0.1。校验内容使用原始 NSO，文件名、顺序或单个版本号不足以建立信任。
#pragma once
#include "clang.hpp"
#include "module_bind.hpp"
#include "package.hpp"
#include <atomic>
#include <stdexcept>
namespace xc::compiler {
using NativeInputs=std::array<std::vector<uint8_t>,std::size(boot::profiles)>;
using Digest=std::array<uint8_t,32>;
consteval Digest digest_from_hex(const char (&str)[65]) {
    auto nibble=[](char c)->uint8_t {
        if(c>='0' && c<='9') return c-'0';
        if(c>='a' && c<='f') return c-'a'+10;
        throw "invalid digest";
    };
    Digest bytes{};
    for(size_t i=0;i<bytes.size();++i) bytes[i]=uint8_t(nibble(str[i*2])*16+nibble(str[i*2+1]));
    return bytes;
}
inline constexpr auto version301=digest_from_hex("9dba7fa5312d47d7cccfa5ff892b54c24c9a06c1d9832663e0594e143254e0ab");
inline bool same_modules(const NativeInputs& modules) {
    std::array<Digest,std::size(boot::profiles)> hashes{};
    for(size_t i=0;i<modules.size();++i) {
        if(!boot::compatible(i,modules[i])) return false;
        hashes[i]=source_digest(modules[i]);
    }
    static_assert(sizeof hashes==32*std::size(boot::profiles));
    return source_digest({reinterpret_cast<const uint8_t*>(&hashes),sizeof hashes})==version301;
}
inline NativeInputs read_inputs(const std::atomic<unsigned>& stop) {
    NativeInputs raw;
    for(unsigned i=0;i<raw.size();++i)
        if(stop || !pack::module(boot::profiles[i].name,raw[i])) throw std::runtime_error("module read failed");
    return raw;
}
}
