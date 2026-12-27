// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <atomic>
#include <chrono>
#include <cstdint>

namespace xc::sky {
// 面板只发送一次请求。计时、匹配和计数都留在渲染线程，不写配置。
inline std::atomic<uint64_t> request{};
inline uint64_t now_ms() {
    using namespace std::chrono;
    return uint64_t(duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
}
struct Probe {
    uint64_t start{};
    unsigned second=12,matched{},extracts{};
    bool cut=false;
    template<class Report>
    void extract(uint64_t current,Report report) {
        const auto requested_ms=request.load(std::memory_order_relaxed);
        if(!requested_ms) {cut=false;return;}
        if(requested_ms!=start) {
            start=requested_ms;
            second=12;
            matched=extracts=0;
        }
        // 控件关闭后的单调时钟。暂停、卡顿或切回桌面都不会延长干预时间。
        const uint64_t elapsed=current>=start ? current-start : 0;
        const unsigned next=elapsed>=12000?12:unsigned(elapsed/1000);
        cut=next>=4 && next<8;
        if(next!=second || next==12) {
            second=next;
            report(second,cut,matched,extracts);
        }
        if(next==12) {
            auto expected=requested_ms;
            request.compare_exchange_strong(expected,0,std::memory_order_relaxed);
        } else ++extracts;
    }
    void applied() { if(cut) ++matched; }
};
inline Probe probe;
}
