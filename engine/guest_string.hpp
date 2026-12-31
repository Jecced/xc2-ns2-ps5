// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>

namespace xc::ps5 {
// 来宾 strcmp 返回首对不同无符号字节的差，写入 W0 时清空高 32 位。
// 只读到第一个终止符，避免跨过来宾映射边界。
inline uint32_t guest_strcmp(const unsigned char* a, const unsigned char* b) {
    while (*a && *a == *b) {
        ++a;
        ++b;
    }
    return static_cast<uint32_t>(int(*a) - int(*b));
}
}
