// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <cstdint>

namespace xc::ps5 {
// 首帧可能在实机演出结束前几十秒就准备好。用开始取后续帧的时刻建立播放基准。
// 仅供提交给播放器的时间戳使用。解码、音频进度和帧排序都保留源时间。
struct MovieClock {
    int64_t anchor=-1,first=0,last_source=-1,last_out=-1,late_peak=0;
    unsigned adjusted=0,frames=0,skipped=0;
    // 只在下一帧也到期时合并已解码的旧画面。不跳压缩包，不影响 AV1 参考链。
    template<class Queue> void catch_up(Queue& ready,int64_t now) {
        if (anchor<0) return;
        const auto due=first+(now-anchor);
        while (ready.size()>1) {
            const auto& a=ready[0];
            const auto& b=ready[1];
            if (a.eos || b.eos || a.pts<=last_source || b.pts<=a.pts || b.pts>due) break;
            ready.pop_front();
            ++skipped;
        }
    }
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
        // 播放器会等到显示时间再申请下一张。禁止把当前时刻再向未来推迟，
        // 否则等待会在后续每帧累加。略早于当前时刻，给下一帧留出追赶空间。
        int64_t out=late>16666667 ? due-12000000 : pts;
        out=std::max(out,last_out+1);
        if (out!=pts) ++adjusted;
        return last_out=out;
    }
};
}
