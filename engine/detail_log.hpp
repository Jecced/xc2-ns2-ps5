// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "nxrt/config.h"
#include "nxrt/log.h"
#include "live_settings.hpp"

namespace xc::ps5 {
// 日志调用点按当前开关判断，避免在工作线程反复读取配置文件。
inline bool detailed_log() {
    static const bool enabled=nxrt::config_get_bool("ps5","detailed_log",false);
    return live_settings.logging(enabled);
}
}

#define XC_DETAIL_I(...) do { if (::xc::ps5::detailed_log()) NXLOG_I(__VA_ARGS__); } while (false)
