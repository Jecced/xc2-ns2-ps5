// SPDX-License-Identifier: GPL-3.0-or-later
// 使用合成像素验证 BC7 往返、透明度、末块补齐和短缓冲区。
#include "astc2bc7.h"
#include "bc7decomp.h"
#include <cassert>
#include <vector>

static void check(unsigned w, unsigned h, uint8_t alpha) {
    std::vector<uint8_t> pixels(w*h*4, 255);
    for (size_t i=3;i<pixels.size();i+=4) pixels[i]=alpha;
    const size_t size=((w+3)/4)*((h+3)/4)*16;
    std::vector<uint8_t> data(size+1, 0x5a);
    assert(a2b_encode_bc7(w,h,pixels.data(),nullptr,data.data(),size-1,nullptr)==A2B_ERR_SIZE);
    assert(data.front()==0x5a);
    assert(a2b_encode_bc7(w,h,pixels.data(),nullptr,data.data(),size,nullptr)==A2B_OK);
    assert(data.back()==0x5a);
    for (size_t i=0;i<size;i+=16) {
        bc7decomp::color_rgba block[16];
        assert(bc7decomp::unpack_bc7(data.data()+i,block));
        for (auto& pixel:block) {
            assert(pixel.r>=253 && pixel.g>=253 && pixel.b>=253);
            assert(std::abs(int(pixel.a)-alpha)<=2);
        }
    }
}

int main() {
    check(64,64,255);
    check(64,64,0);
    check(5,7,128);
    assert(a2b_encode_bc7(1,1,nullptr,nullptr,nullptr,0,nullptr)==A2B_ERR_ARGS);
}
