// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <atomic>
#include <array>
#include <cstdint>
#include <string>
namespace xc::art {
using Id=std::array<uint8_t,64>;
enum class Result { unmanaged,unavailable,invalid,custom,declined,registered };
using Register=int(*)();
inline Register register_title=nullptr;
Result install(const std::string& sys,const std::string& src,const Id& id,Register reg);
bool ready(const std::string& dir,const Id& id);
bool build(const std::string& dir,const Id& id,std::atomic<unsigned>& progress,const std::atomic<unsigned>& stop);
}
