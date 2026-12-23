// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstddef>
#include <cstdint>
namespace xc::ps5 {
// 绑定是实际使用信号，注册只代表潜在使用。等待足够久的小图也能超过新到的大图。
struct UploadRank {
    uint64_t seq;
    unsigned age;
    bool bound, large;
    unsigned score() const { return age + (bound ? 6u : 0u) + (large ? 2u : 0u); }
    bool before(const UploadRank& other) const {
        return score()!=other.score() ? score()>other.score() : seq<other.seq;
    }
};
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
