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
// 在同一提交内记住已失败的大小。压力下只继续尝试能容纳本次请求的小块，
// 槽位再次使用时重新探测。小块不进入固定容量的公共池。
struct UploadAttempt {
    uint64_t ceiling=UploadMemory::chunk;
    enum class Result { ready, exhausted, fatal };
    template<class Try>
    bool acquire(uint64_t bytes,Try request) {
        if (!bytes || bytes>ceiling) return false;
        const uint64_t sizes[]={UploadMemory::chunk,2ull<<20,512ull<<10,128ull<<10};
        for (auto size:sizes) {
            if (size>ceiling) continue;
            if (size<bytes) break;
            const auto outcome=request(size);
            if (outcome==Result::ready) return true;
            if (outcome==Result::fatal) { ceiling=0; return false; }
            ceiling=size==(128ull<<10)?0:size/4;
        }
        return false;
    }
};
}
