"""在电脑上给实际 PS5 过场分配器注入碎片、总量及映射故障，可选真实 dav1d 对照。"""
from pathlib import Path
import subprocess
import sys
import tempfile

mock = r"""
#pragma once
#define XC_MOVIE_SIMULATED 1
#include <sys/mman.h>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <map>
#include <vector>

constexpr int PS5_KERNEL_DIRECT_TYPE_CPU=12, PS5_KERNEL_PROT_CPU_READ=1,
              PS5_KERNEL_PROT_CPU_WRITE=2, PS5_KERNEL_MAP_FIXED=4;
namespace sim {
constexpr size_t mib=1u<<20;
size_t bytes=0, virtual_bytes=0, step=0, fault=0, limit=256*mib, block=8*mib;
int64_t next=0;
bool deny_heap=true, refuse_unmap=false, refuse_release=false;
std::map<int64_t,size_t> live;
bool fail() { return ++step==fault; }
void clean() { assert(!bytes && !virtual_bytes && live.empty()); }
}
extern "C" void* __real_malloc(size_t);
extern "C" void* __wrap_malloc(size_t n) {
    return sim::deny_heap && n==12*sim::mib+63 ? nullptr : __real_malloc(n);
}
static size_t sceKernelGetDirectMemorySize() { return 512*sim::mib; }
static int sceKernelAllocateDirectMemory(int64_t,int64_t,size_t len,size_t align,int,int64_t* id) {
    using namespace sim;
    assert(align==65536 && len%align==0);
    if ((bytes>=60*mib && len>block) || bytes+len>limit || fail()) return -12;
    *id=next;
    next+=len;
    assert(live.emplace(*id,len).second);
    bytes+=len;
    return 0;
}
static int sceKernelReleaseDirectMemory(int64_t id,size_t len) {
    using namespace sim;
    if (refuse_release) { refuse_release=false; return -1; }
    assert(live.at(id)==len);
    live.erase(id);
    bytes-=len;
    return 0;
}
static int sceKernelReserveVirtualRange(void** ptr,size_t n,int,size_t) {
    if (sim::fail()) return -12;
    *ptr=mmap(nullptr,n,PROT_NONE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
    assert(*ptr!=MAP_FAILED);
    sim::virtual_bytes+=n;
    return 0;
}
static int sceKernelMapDirectMemory(void** ptr,size_t n,int,int flags,int64_t id,size_t) {
    assert(sim::live.at(id)==n);
    if (sim::fail()) return -12;
    if (!flags) {
        *ptr=mmap(nullptr,n,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
        assert(*ptr!=MAP_FAILED);
        sim::virtual_bytes+=n;
        return 0;
    }
    assert(flags==PS5_KERNEL_MAP_FIXED);
    return mprotect(*ptr,n,PROT_READ|PROT_WRITE);
}
static int sceKernelMunmap(void* ptr,size_t n) {
    if (sim::refuse_unmap) { sim::refuse_unmap=false; return -1; }
    assert(sim::virtual_bytes>=n && !munmap(ptr,n));
    sim::virtual_bytes-=n;
    return 0;
}
"""
cases = r"""
#include "movie_pool.hpp"
#include <cstdio>
using namespace sim;
using xc::ps5::MoviePool;
int main() {
    MoviePool p;
    Dav1dPicture pic[17]{};
    auto get=[&](size_t i) {
        pic[i].p={3840,2160,DAV1D_PIXEL_LAYOUT_I420,8};
        return p.get(pic+i,&p);
    };
    for (size_t i=0;i<5;++i) assert(!get(i));
    assert(bytes==60*mib);
    // 第六张的每一次分配、预留、固定映射都可能失败。
    for (size_t i=1;i<=25;++i) {
        step=0;
        fault=i;
        assert(get(5)==DAV1D_ERR(ENOMEM));
        assert(bytes==60*mib && virtual_bytes==bytes && live.size()==5);
    }
    fault=0;
    limit=67*mib;
    assert(get(5)==DAV1D_ERR(ENOMEM) && bytes==60*mib && virtual_bytes==bytes);
    deny_heap=false;
    assert(!get(5) && p.fallbacks==1);
    p.put(pic+5,&p);
    p.trim();
    deny_heap=true;
    limit=256*mib;
    block=mib;
    for (size_t i=5;i<16;++i) {
        assert(!get(i));
        auto* b=static_cast<uint8_t*>(pic[i].data[0]);
        for (size_t j=0;j<12*mib;j+=4096) b[j]=uint8_t(i);
        b[12*mib-1]=uint8_t(i);
    }
    assert(get(16)==DAV1D_ERR(ENOMEM) && bytes==192*mib && p.split==11);
    p.trim();
    assert(p.mapped==192*mib && p.highest==16);
    for (size_t i=0;i<16;++i) {
        if (i>=5) assert(static_cast<uint8_t*>(pic[i].data[0])[12*mib-1]==i);
        p.put(pic+i,&p);
    }
    const auto old=step;
    for (size_t i=0;i<16;++i) assert(!get(i));
    assert(step==old && p.split==11);
    for (auto& f:pic) if (f.allocator_data) p.put(&f,&p);
    refuse_unmap=refuse_release=true;
    p.trim();
    assert(bytes && virtual_bytes && p.mapped && !p.active);
    p.trim();
    clean();
    assert(!p.mapped);
    std::puts("4K 16 slots, 1 MiB fragments, 25 failure points, capacity, heap fallback and release retries OK");
}
"""


def main(include, library=None, sample=None):
    with tempfile.TemporaryDirectory() as name:
        work = Path(name)
        (work / "ps5platform").mkdir()
        (work / "ps5platform/kernel.h").write_text(mock, encoding="utf-8")
        cmd = ["g++", "-std=c++20", "-pthread", "-D__PROSPERO__", "-Iengine", "-I", include,
               "-I", work, "-Wl,--wrap=malloc", "-o", work / "test"]
        subprocess.run(cmd + ["-O1", "-fno-omit-frame-pointer", "-fsanitize=address,undefined",
                              "-no-pie", "-x", "c++", "-"], input=cases, encoding="utf-8", check=True)
        subprocess.run([work / "test"], timeout=20, check=True)
        if library and sample:
            subprocess.run(cmd + ["-O2", "tests/movie_memory.cpp", library], check=True)
            subprocess.run([work / "test", sample], timeout=120, check=True)


if __name__ == "__main__":
    main(*sys.argv[1:])
