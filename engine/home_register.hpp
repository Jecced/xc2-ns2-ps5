// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

namespace xc::art {
using Init = int(*)();
using Submit = int(*)(const char*, const char*, void*);
using Term = int(*)();
struct Service {
    Init init;
    Submit submit;
    Term term;
};
inline constexpr int service_missing = -32001;

// 有的系统能在链接时解析导入描述，但并没有向标题进程提供对应的入口。
// 必须在初始化前检查全部三项，不能在服务不完整时产生部分登记操作。
inline int refresh(const Service& service) {
    if (!service.init || !service.submit || !service.term) return service_missing;
    const int initial = service.init();
    if (initial != 0) return initial;
    const int result = service.submit("PPSA89202", "/data/homebrew/", nullptr);
    service.term();
    return result;
}
}
