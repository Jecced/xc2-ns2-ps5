// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <string_view>

namespace xc::movie_crop {
// 3.0.1 的视频底图与字幕共用窗口。仅识别实际绘制，解码器预载期间仍按场景裁剪。
inline bool movie_pass(std::string_view vs, std::string_view fs) {
    return fs.starts_with("63e27f73b316") && vs.starts_with("2b6ff5a45044");
}

template<class V, class S>
inline bool full_window(const V& vp, const S& sc) {
    return vp[0]==0 && vp[1]==0 && vp[2]==3840 && vp[3]==2160 &&
           sc[0]==0 && sc[1]==0 && sc[2]==3840 && sc[3]==2160;
}

// 两端都运行在渲染线程。窗口轮转时绑定到纹理身份和本次提交，重显沿用上次呈现。
struct Window {
    struct Stamp {
        const void* texture{};
        uint64_t id{}, serial{};
    } pending{}, displayed{};

    // 启动画面也会使用相同着色器。首帧可被预载几十秒，时间戳推进后才允许进入。
    // 解码器可能在最后一张画面呈现前销毁，仅连续命中视频绘制时沿用上一帧。
    void draw(const void* t, uint64_t id, uint64_t presents, bool active, int64_t pts) {
        const bool continuing=displayed.texture && displayed.serial==presents;
        if (!(active && pts>0) && !continuing) return;
        pending = {t,id,presents+1};
    }

    bool present(const void* t, uint64_t id, uint64_t serial, bool again) {
        if (!again) {
            displayed = pending.texture==t && pending.id==id && pending.serial==serial ? pending : Stamp{};
            pending = {};
        }
        return t && displayed.texture==t && displayed.id==id && displayed.serial==serial;
    }
};

inline Window window;

inline bool resolve(bool movie, uint32_t w, uint32_t h, uint32_t base_w, uint32_t base_h,
                    uint32_t render_w, uint32_t render_h, int32_t (&crop)[4]) {
    if (!movie || w!=3840 || h!=2160 || crop[0] || crop[1] ||
        crop[2]<=0 || crop[3]<=0 || crop[2]>=3840 || crop[3]>=2160) return false;
    const auto cw=uint32_t(crop[2]), ch=uint32_t(crop[3]);
    if (!(cw==base_w && ch==base_h) && !(cw==render_w && ch==render_h)) return false;
    crop[2]=3840;
    crop[3]=2160;
    return true;
}
} // namespace xc::movie_crop
