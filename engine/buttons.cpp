// SPDX-License-Identifier: GPL-3.0-or-later
// 将上游提示层生成的 RGBA 图块编码为 BC7，原始图集始终留在用户端。
#include "astc2bc7.h"
#include "bc7enc.h"
#include <algorithm>
#include <cstring>
#include <mutex>

extern "C" a2b_status a2b_encode_bc7(uint32_t w, uint32_t h, const uint8_t* src,
        const a2b_options* options, void* dest, size_t capacity, a2b_stats* stats) {
    if (stats) *stats={};
    if (!src || !dest || !w || !h || w>16384 || h>16384) return A2B_ERR_ARGS;
    const size_t cols=(w+3)/4, rows=(h+3)/4;
    if (capacity < cols*rows*BC7ENC_BLOCK_SIZE) return A2B_ERR_SIZE;
    static std::once_flag initialized;
    std::call_once(initialized,bc7enc_compress_block_init);
    bc7enc_compress_block_params params{};
    bc7enc_compress_block_params_init(&params);
    if (!options || !options->perceptual) bc7enc_compress_block_params_init_linear_weights(&params);
    auto* out=static_cast<uint8_t*>(dest);
    for (uint32_t y=0;y<h;y+=4) for (uint32_t x=0;x<w;x+=4) {
        alignas(16) uint8_t block[64];
        for (unsigned j=0;j<4;++j) {
            auto* row=src+size_t(std::min(y+j,h-1))*w*4;
            for (unsigned i=0;i<4;++i)
                std::memcpy(block+j*16+i*4,row+4*std::min(x+i,w-1),4);
        }
        // 返回值表示块是否含透明像素，不表示压缩是否成功。
        bc7enc_compress_block(out,block,&params);
        out+=BC7ENC_BLOCK_SIZE;
    }
    return A2B_OK;
}
