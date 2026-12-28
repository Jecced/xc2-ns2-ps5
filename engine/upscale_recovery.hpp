// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>

namespace xc::ps5 {
// 自动档会频繁改变有效区域。使用相同上限的输入图，避免跟随每个尺寸重建 FSR。
inline bool auto_inputs(unsigned w,unsigned h,unsigned ow,unsigned oh) {
    return ow==1920 && oh==1080 && w<=1280 && h<=720;
}
// 切出动态档时菜单请求已清零，队列里仍可能有小于 1440p 的上一档画面。
// 让准备纹理和 FSR 使用同一判断，避免为这最后一帧再建一次固定尺寸上下文。
constexpr bool dynamic_inputs(unsigned w,unsigned h,unsigned ow,unsigned oh,bool requested) {
    return ow==2560 && oh==1440 && w && h && w<=ow && h<=oh &&
           (requested || w<ow || h<oh);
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
