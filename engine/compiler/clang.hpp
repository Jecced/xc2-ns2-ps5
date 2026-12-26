// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>
namespace xc::compiler {
std::array<uint8_t,32> source_digest(std::span<const uint8_t> data);
bool object(const std::string& code, std::vector<char>& out, std::string& why);
bool object_cpp20(const std::string& code,std::vector<char>& out,std::string& why);
// 独立编译试验专用。缓存只用于复测，不得当作可信代码直接执行。
bool cached(const std::string& path,const std::string& code,std::vector<char>& out,std::string& why,bool& hit);
bool cached_cpp20(const std::string& path,const std::string& code,std::vector<char>& out,std::string& why,bool& hit);
}
