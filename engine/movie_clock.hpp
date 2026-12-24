// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <cstdint>

namespace xc::ps5 {
// 首帧可能在实机演出结束前几十秒就准备好。用开始取后续帧的时刻建立播放基准。
// 仅供提交给播放器的时间戳使用。解码、音频进度和帧排序都保留源时间。
struct MovieClock {
    int64_t anchor=-1,first=0,last_source=-1,last_out=-1,late_peak=0;
    unsigned adjusted=0,frames=0;
    int64_t present(int64_t pts,int64_t now) {
        if (pts<0) return pts;
        if (pts==last_source) return last_out;
        if (pts<last_source) *this={};
        ++frames;
        last_source=pts;
        if (!pts) return last_out=0;
        if (anchor<0) { anchor=now; first=pts; }
        const auto due=first+(now-anchor);
        const auto late=due-pts;
        late_peak=std::max(late_peak,late);
        // 保留按时到达的帧。落后超过半个 30 Hz 周期时，为一次提交留出 8 ms。
        // 连续出帧时保留递增顺序，避免把同一批解出的图片标成相同时间。
        int64_t out=late>16666667 ? due+8000000 : pts;
        out=std::max(out,last_out+1);
        if (out!=pts) ++adjusted;
        return last_out=out;
    }
};
}
