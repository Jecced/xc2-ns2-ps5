// SPDX-License-Identifier: GPL-3.0-or-later
// 显式列出来宾对象可引用的宿主接口。导出地址取自本次静态链接，不从磁盘读取。
#pragma once
#include <gamecode_link.h>
#include <span>
namespace xc::compiler::nx {
std::span<const GameExport> engine_exports();
}
