// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <span>

namespace xc::art {
// 主程序附加信息按小端的类型、长度连续排列。只接受一条完整的 JPEG 记录。
// 不扫描压缩数据，不把原包中的任意字节作为图片交给解码器。
inline std::span<const uint8_t> icon_jpeg(std::span<const uint8_t> data) {
    auto u32=[](const uint8_t* b) {
        return uint32_t(b[0]) | uint32_t(b[1])<<8 | uint32_t(b[2])<<16 | uint32_t(b[3])<<24;
    };
    std::span<const uint8_t> icon;
    for(unsigned i=0;!data.empty();++i) {
        if(i>=128 || data.size()<8) return {};
        const auto tag=u32(data.data()),n=u32(data.data()+4);
        data=data.subspan(8);
        if(n>data.size()) return {};
        if(tag==3) {
            if(!icon.empty() || n<5 || n>(1u<<20) || data[0]!=255 || data[1]!=216 ||
               data[2]!=255 || data[n-2]!=255 || data[n-1]!=217) return {};
            icon=data.first(n);
        }
        data=data.subspan(n);
    }
    return icon;
}
}
