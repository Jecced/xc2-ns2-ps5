// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

namespace xc::ps5 {
// 使用差值比较，不让畸形的长度绕回低地址。
constexpr bool overlaps(uint64_t a,uint64_t n,uint64_t b,uint64_t m) {
    return n && m && (a<=b ? b-a<n : a-b<m);
}

// 只借用播放器按本移植层返回的精确尺寸分配的单张 NV12 图，绝不释放播放器的内存。
// 对尺寸变化、老格式和输出地址重叠保留原来的私有缓冲。
class MovieImage {
    std::vector<uint8_t> own;
    uint8_t* external=nullptr;
    size_t bytes=0;
public:
    bool borrowed() const { return external!=nullptr; }
    size_t size() const { return external?bytes:own.size(); }
    bool empty() const { return size()==0; }
    uint8_t* data() { return external?external:own.data(); }
    const uint8_t* data() const { return external?external:own.data(); }
    uint8_t& operator[](size_t i) { return data()[i]; }
    const uint8_t& operator[](size_t i) const { return data()[i]; }
    void resize(size_t n) {
        if (external && n==bytes) return;
        own.resize(n);
        external=nullptr;
    }
    void assign(size_t n,uint8_t v) {
        resize(n);
        if (n) std::memset(data(),v,n);
    }
    template<class Writable> bool borrow(uint64_t addr,uint64_t length,unsigned w,unsigned h,
                                         unsigned format,unsigned count,uint64_t pool,uint64_t pref,
                                         Writable writable) {
        if (!empty() || format!=3 || count!=1 || w!=3840 || h!=2160 ||
            !addr || (addr&4095) || length!=uint64_t(w)*h*3/2 || length>UINT64_MAX-addr ||
            overlaps(addr,length,pool,16) || overlaps(addr,length,pref,24) ||
            !writable(addr,length)) return false;
        external=reinterpret_cast<uint8_t*>(addr);
        bytes=length;
        return true;
    }
    void protect(const void* out,size_t len) {
        if (external && out && overlaps(reinterpret_cast<uint64_t>(out),len,
                                       reinterpret_cast<uint64_t>(external),bytes)) {
            own.assign(external,external+bytes);
            external=nullptr;
        }
    }
};
}
