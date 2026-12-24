// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <string>
#include <vector>
namespace xc::compiler {
bool object(const std::string& code, std::vector<char>& out, std::string& why);
}
