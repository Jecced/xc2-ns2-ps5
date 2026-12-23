// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstddef>
#include <string>
#include <vector>
namespace nxrt::cheats {
struct RuntimeEntry { std::string mod,title; bool running; };
std::vector<RuntimeEntry> runtime_entries();
bool set_running(std::size_t index,const RuntimeEntry& item);
}
