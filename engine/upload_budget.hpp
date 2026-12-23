// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstddef>
#include <cstdint>
namespace xc::ps5 {
struct UploadBudget {
    size_t count;
    uint64_t left;
    bool first=true;
    bool take(uint64_t bytes) {
        // 单张大图允许独占一次提交，否则它永远无法预上传。
        if (!count || !bytes || (!first && bytes>left)) return false;
        left=bytes>=left ? 0 : left-bytes;
        first=false;
        --count;
        return true;
    }
};
}
