// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <atomic>
#include <cstdint>
namespace xc165 {
// 预载只负责识别文件。由原生字幕设置和视频时间戳共同触发，每档至多一次。
inline unsigned phase(int64_t pts) {
    if (pts==0) return 1;
    if (pts>=1900000000 && pts<4000000000LL) return 2;
    if (pts>=6300000000LL && pts<8000000000LL) return 3;
    if (pts>=10000000000LL && pts<13000000000LL) return 4;
    return 0;
}
inline std::atomic<bool> armed{};
inline std::atomic<unsigned> seen{},request{},sequence{},epoch{},tick{},until{};
inline void arm(bool target) {
    armed.store(target);
    if (!target) { request=0; until=0; }
}
inline bool select(unsigned n,int64_t pts) {
    const unsigned p=phase(pts);
    if (!armed || !p || (seen.fetch_or(1u<<p)&(1u<<p))) return false;
    sequence=n;
    until=tick.load()+32;
    epoch=p;
    request=p;
    return true;
}
struct Trigger {
    uint64_t previous=UINT64_MAX,at=0;
    unsigned pending=0;
    unsigned submit(uint64_t frame,bool busy) {
        if (previous==frame) return 0;
        previous=frame;
        ++tick;
        if (!armed) { pending=0; return 0; }
        if (unsigned next=request.exchange(0)) { pending=next; at=frame+6; }
        if (frame>at+9) pending=0;
        if (!pending || busy || frame<at) return 0;
        auto p=pending; pending=0; return p;
    }
};
}
