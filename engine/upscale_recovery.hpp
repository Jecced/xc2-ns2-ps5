// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>

namespace xc::ps5 {
// 自动档会频繁改变有效区域。使用相同上限的输入图，避免跟随每个尺寸重建 FSR。
inline bool auto_inputs(unsigned w,unsigned h,unsigned ow,unsigned oh) {
    return ow==1920 && oh==1080 && w<=1280 && h<=720;
}
struct UpscaleRecovery {
    bool sdk_blocked{};
    unsigned retry{},delay{};
    void reset() { *this={}; }
    void failed() {
        delay=delay==0?6:delay<96?delay*2:96;
        retry=delay;
    }
    bool wait() {
        if (!retry) return false;
        --retry;
        return true;
    }
    void recovered() { retry=delay=0; }
};
}
