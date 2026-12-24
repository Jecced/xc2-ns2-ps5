// SPDX-License-Identifier: GPL-3.0-or-later
// 分别不带参数、带参数运行，模拟两次启动。
#include "../engine/detail_log.hpp"
#include <cassert>
#include <string_view>

namespace {
bool requested{};
unsigned reads{},writes{};
}
namespace nxrt {
bool config_get_bool(const char* section,const char* key,bool def) {
    assert(std::string_view(section)=="ps5" && std::string_view(key)=="detailed_log" && !def);
    ++reads;
    return requested;
}
void logf(LogLevel,const char*,const char*,...) { ++writes; }
}
int main(int argc,char**) {
    requested=argc>1;
    const unsigned expected=requested?2:0;
    unsigned work=0;
    XC_DETAIL_I("test","%u",++work);
    requested=!requested;
    XC_DETAIL_I("test","%u",++work);
    assert(work==expected && writes==expected && reads==1);
    NXLOG_W("test","warning");
    NXLOG_E("test","error");
    assert(writes==expected+2);
}
