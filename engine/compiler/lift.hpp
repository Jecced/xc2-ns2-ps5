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
std::vector<uint64_t> entries(unsigned index,const std::vector<uint8_t>& nso);
Report lift(unsigned index,const std::vector<uint8_t>& nso,Sink sink,void* context);
}
