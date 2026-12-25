// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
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
std::vector<uint64_t> entries(unsigned index,const std::vector<uint8_t>& nso);
Report lift(unsigned index,const std::vector<uint8_t>& nso,Sink sink,void* context);
}
