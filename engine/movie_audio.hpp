// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <atomic>

namespace xc::ps5 {
inline std::atomic<bool> movie_audio_active{};
struct MovieSamples {
    uint64_t addr=0;
    bool corrected=false;
};

// 过场计时输出描述符的末字段在不同启动中可能是浮点位型或地址，不能按具体值识别。
// 仅在播放期间为专用流的 40 毫秒首包和 800 帧常规包兼容超出整个缓冲的字段。
// 合法偏移不变。调用者对兼容路径先核实整块映射，播放时再核实实际样本。
constexpr MovieSamples movie_samples(bool output,unsigned rate,unsigned channels,
                                     uint64_t base,uint64_t capacity,uint64_t size,uint64_t offset,
                                     bool movie_stream=false) {
    if (!base || !size || size>capacity) return {};
    const bool fix=movie_stream && output && rate==48000 && channels==2 && !(base&4095) &&
                   capacity==8192 && (size==7680 || size==3200) && offset>capacity &&
                   base<=UINT64_MAX-capacity;
    if (fix) offset=0;
    if (offset>capacity-size || offset>UINT64_MAX-base || size>UINT64_MAX-(base+offset)) return {};
    return {base+offset,fix};
}
}
