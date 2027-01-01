// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>
namespace xc::compiler {
enum class Codegen { standard, optimized };
std::array<uint8_t,32> source_digest(std::span<const uint8_t> data);
bool object(const std::string& code, std::vector<char>& out, std::string& why);
bool object_cpp20(const std::string& code,std::vector<char>& out,std::string& why);
// 文件头内的摘要只能检查损坏。运行前另外核对构建时固定的整套摘要。
bool cached(const std::string& path,const std::string& code,std::vector<char>& out,std::string& why,bool& hit);
bool cached_cpp20(const std::string& path,const std::string& code,std::vector<char>& out,std::string& why,bool& hit,Codegen mode=Codegen::standard);
bool fresh_cpp20(const std::string& path,const std::string& code,std::vector<char>& out,std::string& why,Codegen mode=Codegen::standard);
}
