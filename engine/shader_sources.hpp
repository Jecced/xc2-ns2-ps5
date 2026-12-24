// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <atomic>
#include <array>
#include <cstdint>
#include <vector>
#include <string>
namespace xc::shaders {
using Program=std::array<uint64_t,3>;
struct Stats { unsigned records=0,distinct=0,embedded=0; };
using Sink=bool(*)(uint64_t key,const uint8_t* code,size_t bytes,const uint8_t* ctrl,void* context);
bool scan(std::atomic<unsigned>& progress,const std::atomic<unsigned>& stop,Stats& stats,
          std::vector<Program>& programs,Sink sink=nullptr,void* context=nullptr);
bool existing_programs(const std::string& path);
bool write_programs(const std::string& path,const std::vector<Program>& programs);
}
