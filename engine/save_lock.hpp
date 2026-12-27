// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <mutex>
namespace xc::saves {
// 与游戏提交和断电恢复串行。菜单不读取工作副本，也不在持锁时调用游戏的存档接口。
inline std::mutex transaction;
}
