// SPDX-License-Identifier: GPL-3.0-or-later
// LLVM 18.1.8 的 PS5 目标，按固定顺序对每个对象的 SHA-256 再做一次 SHA-256。
// 仅含校验值。每次改变转换、编译选项或上游头文件，都应使用独立空目录重新验证。
#pragma once
#include "nx_inputs.hpp"
namespace xc::compiler {
inline constexpr unsigned releaseUnits=97;
#if XC_MAIN_O2
inline constexpr auto releaseObjects=digest_from_hex("93e9bd2147478bacdeb14391a06a180178ec5afa01256801b748338e07a8229b");
#else
inline constexpr auto releaseObjects=digest_from_hex("51851ced1effa3eee91fdd40692f3a450c0099dc343afa35a2fe746db4ff489a");
#endif
}
