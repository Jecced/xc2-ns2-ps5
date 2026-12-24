// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <dav1d/picture.h>
#include <algorithm>
#include <utility>
#include <cstddef>

namespace xc::ps5 {
// 按 I420 可见字节数估算预读水位。解码器内部参考图像和行对齐另计。
constexpr size_t movie_ahead(unsigned w,unsigned h,size_t normal) {
    if (!w || !h) return normal;
    const uint64_t bytes=uint64_t(w)*h*3/2;
    const uint64_t budget=(bytes>(8u<<20)?24ull:48ull)<<20;
    return std::clamp<size_t>(budget/bytes,1,normal);
}
// dav1d 返回的图片随队列移动，出队、丢弃和异常清理均只释放一次。
struct MovieFrame {
    Dav1dPicture pic{};
    MovieFrame()=default;
    MovieFrame(const MovieFrame&)=delete;
    MovieFrame& operator=(const MovieFrame&)=delete;
    MovieFrame(MovieFrame&& o) noexcept : pic(std::exchange(o.pic,Dav1dPicture{})) {}
    MovieFrame& operator=(MovieFrame&& o) noexcept {
        if (this!=&o) {
            release();
            pic=std::exchange(o.pic,Dav1dPicture{});
        }
        return *this;
    }
    void release() noexcept {
        if (pic.data[0]) dav1d_picture_unref(&pic);
    }
    ~MovieFrame() { release(); }
};
}
