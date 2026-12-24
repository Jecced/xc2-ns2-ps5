// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <atomic>
#include <array>
#include <cstdint>
#include <string>
namespace xc::art {
using Id=std::array<uint8_t,64>;
bool ready(const std::string& dir,const Id& id);
bool build(const std::string& dir,const Id& id,std::atomic<unsigned>& progress,const std::atomic<unsigned>& stop);
}
