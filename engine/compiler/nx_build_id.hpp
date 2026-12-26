// SPDX-License-Identifier: GPL-3.0-or-later
// LLVM 18.1.8 的 PS5 目标，按固定顺序对每个对象的 SHA-256 再做一次 SHA-256。
// 仅含校验值。每次改变转换、编译选项或上游头文件，都应使用独立空目录重新验证。
#pragma once
#include "nx_inputs.hpp"
namespace xc::compiler {
inline constexpr unsigned releaseUnits=97;
inline constexpr auto releaseObjects=digest_from_hex("56d9aa1c8c3281546132a34dba67e295366a20e3ab1147bb475d4bc626b51622");
}
