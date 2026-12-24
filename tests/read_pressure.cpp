// SPDX-License-Identifier: GPL-3.0-or-later
// 独立进程内按大小注入堆分配失败，使用人工构造的 Zstd 原文块。
#include "seek.hpp"
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>

namespace {
constexpr size_t MiB=1<<20;
size_t target=0;
unsigned remaining=0;
std::vector<uint8_t> frame{0x28,0xb5,0x2f,0xfd,0,0x58};
}
void* operator new(size_t n) {
    if (remaining && n==target) { --remaining; throw std::bad_alloc(); }
    if (auto* p=std::malloc(n?n:1)) return p;
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p,size_t) noexcept { std::free(p); }
namespace xc::pack {
bool fetch(int fd,uint64_t offset,void* out,size_t len) {
    assert(fd==11 && offset<=frame.size() && len<=frame.size()-offset);
    std::memcpy(out,frame.data()+offset,len);
    return true;
}
}
int main() {
    using namespace xc::pack;
    constexpr size_t total=4*MiB, block=128*1024;
    for (size_t pos=0;pos<total;pos+=block) {
        unsigned word=(block<<3)|(pos+block==total);
        for (int k:{0,8,16}) frame.push_back(uint8_t(word>>k));
        frame.insert(frame.end(),block,uint8_t(1+pos/block));
    }
    Entry e{total,0,frame.size(),1};
    uint8_t bytes[128]{};
    for (size_t size:{MiB,total+block,size_t(65536)}) {
        Reader r(11,"");
        target=size;
        remaining=1;
        bool ok=false;
        try { ok=r.grouped(e,2*MiB+12,bytes,sizeof bytes); }
        catch (const std::bad_alloc&) {
            std::fprintf(stderr,"读取抛出 bad_alloc，失败分配 %zu 字节\n",size);
            return 2;
        }
        assert(ok && remaining==0);
        for (auto v:bytes) assert(v==17);
        assert(r.grouped(e,0,bytes,sizeof bytes) && bytes[0]==1);
    }
    Reader r(11,"");
    target=total+block;
    remaining=2;
    assert(!r.read(e,0,bytes,sizeof bytes) && remaining==0);
    assert(r.read(e,3*MiB,bytes,sizeof bytes) && bytes[0]==25);
    for (unsigned j=0;j<8;++j)
        assert(r.grouped(e,j*65536,bytes,sizeof bytes));
    target=65536;
    remaining=1;
    for (unsigned j=0;j<4096;++j) {
        auto pos=(j%64)*65536;
        assert(r.grouped(e,pos,bytes,sizeof bytes) && bytes[0]==1+pos/block);
    }
    assert(remaining==1);
    std::puts("输入、输出、小页分配失败、重试上限、失败后回读和连续换页通过");
}
