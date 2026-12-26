// SPDX-License-Identifier: GPL-3.0-or-later
// 仅用合成 TLV 检查元数据边界。这里的伪 JPEG 标记不进入图像解码器。
#include "home_icon.hpp"
#include <cassert>
#include <vector>

int main() {
    using namespace xc::art;
    using Bytes=std::vector<uint8_t>;
    const Bytes item{3,0,0,0,6,0,0,0,255,216,255,1,255,217};
    const Bytes unknown{42,0,0,0,1,0,0,0,8};
    assert(icon_jpeg({}).empty());
    assert(icon_jpeg(unknown).empty());
    for(size_t n=1;n<item.size();++n) assert(icon_jpeg({item.data(),n}).empty());
    Bytes data=unknown;
    data.insert(data.end(),item.begin(),item.end());
    data.insert(data.end(),unknown.begin(),unknown.end());
    auto jpeg=icon_jpeg(data);
    assert(jpeg.size()==6 && jpeg.data()==data.data()+unknown.size()+8);
    data.pop_back();
    assert(icon_jpeg(data).empty());
    data=item;
    data.insert(data.end(),item.begin(),item.end());
    assert(icon_jpeg(data).empty());
    for(unsigned i:{4,7,8,9,10,12,13}) {
        data=item;
        data[i]^=255;
        assert(icon_jpeg(data).empty());
    }
    data.assign(128*8,0);
    data.insert(data.end(),item.begin(),item.end());
    assert(icon_jpeg(data).empty());
}
