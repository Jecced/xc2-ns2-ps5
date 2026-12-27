// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstddef>
#include <cstdint>

namespace xc::ps5 {
// 仅改变常驻容量，不改变序号、同时在途的提交数或上传对齐。
struct UploadMemory {
    static constexpr uint64_t base=2ull<<20;
    static constexpr uint64_t chunk=8ull<<20;
    static constexpr size_t idle=8;
    static constexpr uint32_t sets=8192;
    static constexpr bool fits(uint64_t offset,uint64_t size) {
        return offset<=base && size<=base-offset;
    }
};
}
