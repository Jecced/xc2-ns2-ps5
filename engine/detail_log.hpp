// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "nxrt/config.h"
#include "nxrt/log.h"

namespace xc::ps5 {
// 媒体接口在启动时注册。各线程共享同一份启动值，和性能日志开关相互独立。
inline bool detailed_log() {
    static const bool enabled=nxrt::config_get_bool("ps5","detailed_log",false);
    return enabled;
}
}

#define XC_DETAIL_I(...) do { if (::xc::ps5::detailed_log()) NXLOG_I(__VA_ARGS__); } while (false)
