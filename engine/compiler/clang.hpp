// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <string>
#include <vector>
namespace xc::compiler {
bool object(const std::string& code, std::vector<char>& out, std::string& why);
}
namespace xc::compiler {
// 独立编译试验专用。缓存只用于复测，不得当作可信代码直接执行。
bool cached(const std::string& path,const std::string& code,std::vector<char>& out,std::string& why,bool& hit);
}
