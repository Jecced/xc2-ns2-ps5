"""对比生成的 PS5 过场直写路径和原来的两次转换，检查图像生存期。"""
from pathlib import Path
import subprocess
import sys
import tempfile


def main(runtime):
    media = runtime / "src/media"
    source = (media / "video_codec.cpp").read_text(encoding="utf-8")
    picture = source[source.index("struct Picture {"):source.index("struct BufInfo {")]
    start = source.index("    const auto& src=p.frame.pic;")
    end = source.index("\n}", start)
    body = source[start:end]
    reference = body[body.index("    image.assign("):]
    code = r'''
#include "nv12_convert.h"
#include "av1_queue.hpp"
#include "movie_image.hpp"
using xc::ps5::MovieImage;
#include <cassert>
#include <vector>
#include <deque>
using nxrt::media::i420_to_nv12;
using xc::ps5::movie_ahead;
unsigned released{};
extern "C" void dav1d_picture_unref(Dav1dPicture* p) {
    assert(p->data[0]);
    ++released;
    *p={};
}
''' + picture + '''
template<class Image> void direct(const Picture& p,size_t pw,size_t ph,Image& image) {
''' + body + '''
}
void old(const Picture& p,size_t pw,size_t ph,std::vector<uint8_t>& image) {
''' + reference + r'''
}
void test(unsigned w,unsigned h,unsigned pw,unsigned ph) {
    const unsigned sy=w+8,suv=(w+1)/2+16;
    std::vector<uint8_t> y(sy*h),u(suv*((h+1)/2)),v(u.size());
    for (size_t i=0;i<y.size();++i) y[i]=uint8_t(i*7);
    for (size_t i=0;i<u.size();++i) { u[i]=uint8_t(i*3); v[i]=uint8_t(100-i); }
    Picture a,b;
    a.w=b.w=(w+1)&~1u;
    a.h=b.h=(h+1)&~1u;
    auto& pic=a.frame.pic;
    pic.p.w=w; pic.p.h=h;
    pic.stride[0]=sy; pic.stride[1]=suv;
    pic.data[0]=y.data(); pic.data[1]=u.data(); pic.data[2]=v.data();
    b.nv12.resize(b.w*b.h*3/2);
    i420_to_nv12(b.nv12.data(),b.w,b.h,w,h,y.data(),sy,u.data(),suv,v.data(),suv);
    std::vector<uint8_t> out(pw*ph*3/2,255),expected;
    auto* buffer=out.data();
    std::deque<Picture> ready;
    ready.push_back(std::move(a));
    Picture p=std::move(ready.front());
    ready.clear();
    direct(p,pw,ph,out);
    old(b,pw,ph,expected);
    assert(out.data()==buffer && out==expected && p.nv12.empty());
    if (pw==3840 && ph==2160) {
        const size_t bytes=pw*ph*3/2;
        std::vector<uint8_t> region(bytes+8192,0xa9);
        auto addr=(reinterpret_cast<uint64_t>(region.data())+4096)&~uint64_t(4095);
        auto* mem=reinterpret_cast<uint8_t*>(addr);
        MovieImage tmp;
        auto allow=[](uint64_t,size_t){return true;};
        auto deny=[](uint64_t,size_t){return false;};
        assert(!tmp.borrow(addr,bytes,pw,ph,3,1,0,0,deny));
        assert(!tmp.borrow(addr,bytes-1,pw,ph,3,1,0,0,allow));
        assert(!tmp.borrow(addr,bytes,pw,ph,3,2,0,0,allow));
        assert(!tmp.borrow(addr,bytes,pw,ph,6,1,0,0,allow));
        assert(!tmp.borrow(addr,bytes,pw,ph,3,1,addr+4,0,allow));
        assert(!tmp.borrow(addr,bytes,pw,ph,3,1,0,addr-16,allow));
        assert(!tmp.borrow(addr+1,bytes,pw,ph,3,1,0,0,allow));
        assert(!tmp.borrow(UINT64_MAX-4095,bytes,pw,ph,3,1,0,0,allow));
        assert(tmp.borrow(addr,bytes,pw,ph,3,1,0,0,allow));
        tmp.assign(bytes,128);
        std::memset(tmp.data(),16,pw*ph);
        assert(tmp.borrowed() && tmp.data()==mem && tmp[0]==16 && tmp[pw*ph]==128);
        direct(p,pw,ph,tmp);
        assert(tmp.borrowed() && tmp.data()==mem && !std::memcmp(mem,expected.data(),bytes));
        assert(mem[-1]==0xa9 && mem[bytes]==0xa9);
        tmp.protect(mem+bytes,32);
        assert(tmp.borrowed());
        tmp.protect(mem+bytes-1,1);
        assert(!tmp.borrowed() && !std::memcmp(tmp.data(),expected.data(),bytes));
        MovieImage resized;
        assert(resized.borrow(addr,bytes,pw,ph,3,1,0,0,allow));
        resized.resize(bytes/4);
        assert(!resized.borrowed() && resized.size()==bytes/4);
    }
}
int main() {
    static_assert(movie_ahead(3840,2160,24)==2 && movie_ahead(1920,1080,24)==16);
    static_assert(movie_ahead(1280,720,24)==24 && movie_ahead(1920,1080,4)==4);
    test(3840,2160,3840,2160);
    test(63,31,64,32);
    test(61,31,70,42);
    test(61,31,48,30);
    test(129,31,94,44);
    test(65,49,86,40);
    assert(released==6);
    { std::vector<Picture> discard(24);
      for (auto& f:discard) f.frame.pic.data[0]=&released;
      discard[0]=std::move(discard[1]);
      discard.clear(); }
    assert(released==30);
}
'''
    with tempfile.TemporaryDirectory() as folder:
        target = Path(folder) / "check"
        subprocess.run(["g++", "-std=c++20", "-O1", "-fsanitize=address,undefined",
                        "-fno-omit-frame-pointer", "-no-pie", "-Iengine", "-I", media,
                        "-I", runtime / "third_party/dav1d/include", "-x", "c++", "-", "-o", target],
                       input=code, encoding="utf-8", check=True)
        subprocess.run([target], cwd=folder, timeout=20, check=True)
    print("4K 共享输出与重叠回退、奇数补齐、黑边、裁切和帧移动释放通过")


if __name__ == "__main__":
    main(Path(sys.argv[1]))
