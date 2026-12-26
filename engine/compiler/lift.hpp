// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <array>
#include <map>
#include <set>
#include <string>
#include <vector>
namespace xc::compiler {
struct Report {
    size_t units=0,functions=0,traps=0;
};
using Sink=void(*)(void*,const std::string&,const std::string&);
// 仅供对照。只输出完整的直线整数函数，不解析调用、异常和站点。
struct LeafStats {size_t examined=0,accepted=0,operations=0;};
LeafStats integer_leaves(unsigned index,const std::vector<uint8_t>& nso,Sink sink,void* context);
struct Coverage {
    std::vector<uint64_t> missing;
    size_t stubs=0,guarded=0;
    size_t functions=0,candidates=0,operations=0,unknown=0,fallthrough=0,unresolved=0,dispatch=0;
};
// 仅供离线编译验证。一个函数中任何位置不能转换，整段拒绝。
struct NativeSites {
    using Hash=std::array<uint8_t,32>;
    struct Caption {
        uint64_t pc;
        size_t length;
        Hash expected;
        std::string before,after;
        bool retain;
    };
    std::map<uint64_t,std::vector<Caption>> captions;
    std::string cue;
    std::map<uint64_t,Hash> assist;
    std::set<uint64_t> entry,middle,before,noinline;
};
Coverage native_units(unsigned index,const std::vector<uint8_t>& nso,Sink sink,void* context,const NativeSites& sites,
                      std::string* registration=nullptr);
std::vector<uint64_t> entries(unsigned index,const std::vector<uint8_t>& nso);
Report lift(unsigned index,const std::vector<uint8_t>& nso,Sink sink,void* context);
}
