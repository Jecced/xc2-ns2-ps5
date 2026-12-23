// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace xc::pack {
// 与压制工具的 zlib.crc32 一致。只用于检出传输、存储错误。
inline uint32_t block_crc(const uint8_t* data,size_t n) {
    static constexpr auto table=[] {
        std::array<std::array<uint32_t,256>,8> t{};
        for (unsigned i=0;i<256;++i) {
            uint32_t r=i;
            for (int j=0;j<8;++j) r=(r>>1)^((r&1)?0xedb88320u:0);
            t[0][i]=r;
        }
        for (unsigned k=1;k<t.size();++k) for (unsigned i=0;i<256;++i) {
            const auto v=t[k-1][i];
            t[k][i]=(v>>8)^t[0][v&255];
        }
        return t;
    }();
    uint32_t crc=~0u;
    while (n>=8) {
        uint32_t v;
        std::memcpy(&v,data,4);
        v^=crc;
        crc=table[7][v&255]^table[6][(v>>8)&255]^table[5][(v>>16)&255]^table[4][v>>24]^
            table[3][data[4]]^table[2][data[5]]^table[1][data[6]]^table[0][data[7]];
        data+=8;
        n-=8;
    }
    while (n--) crc=(crc>>8)^table[0][(crc^*data++)&255];
    return ~crc;
}
}
