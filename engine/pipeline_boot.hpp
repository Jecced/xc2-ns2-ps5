// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>

namespace xc::ps5::prime {
struct Progress {
    unsigned total{},built{},failed{};
    unsigned done() const { return built+failed; }
    bool complete() const { return done()>=total; }
};
// 仅用于新建驱动缓存。超时直接交还原异步队列，永远不取消绘制，也不把失败伪装成命中。
struct Budget {
    unsigned last{};
    int64_t changed{};
    bool wait(Progress p,int64_t elapsed_ms) {
        if(p.done()!=last) {
            last=p.done();
            changed=elapsed_ms;
        }
        return !p.complete() && elapsed_ms<75000 && elapsed_ms-changed<12000;
    }
};
bool begin();
Progress progress();
void persist();
}
