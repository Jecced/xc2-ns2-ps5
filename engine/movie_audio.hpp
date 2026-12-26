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

// 部分过场输出描述符的末字段固定为 0x3f800000，与实际缓冲区大小不符。
// 只识别已观察到的页对齐、8 KiB、立体声 PCM16 组合。调用者在入队和播放时均核实映射。
constexpr MovieSamples movie_samples(bool output,unsigned rate,unsigned channels,
                                     uint64_t base,uint64_t capacity,uint64_t size,uint64_t offset) {
    if (!base || !size || size>capacity) return {};
    const bool fix=output && rate==48000 && channels==2 && !(base&4095) &&
                   capacity==8192 && !(size&3) && offset==0x3f800000ull;
    if (fix) offset=0;
    if (offset>capacity-size || offset>UINT64_MAX-base || size>UINT64_MAX-(base+offset)) return {};
    return {base+offset,fix};
}
}
