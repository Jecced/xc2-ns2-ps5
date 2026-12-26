// SPDX-License-Identifier: GPL-3.0-or-later
// 正式版流水线只读回编译对象，不调用任何来宾函数。
#include "nx_cache.hpp"
#include <cassert>
#include <chrono>
#include <cstdio>
extern "C" const char _binary_headers_cpp_start[],_binary_headers_cpp_end[];
namespace xc::pack { bool mount_trial(const std::string&,const std::string&); }
int main(int argc,char** argv) try {
    using namespace xc::compiler;
    using Clock=std::chrono::steady_clock;
    const auto start=Clock::now();
    if(argc!=4 || !xc::pack::mount_trial(argv[1],argv[2])) return 2;
    const size_t n=uintptr_t(_binary_headers_cpp_end)-uintptr_t(_binary_headers_cpp_start);
    if(!n || n>(8u<<20)) return 3;
    std::atomic<unsigned> progress{},stop{};
    auto raw=read_inputs(stop);
    const auto compile=Clock::now();
    std::string header(_binary_headers_cpp_start,n);
    NativeCache data;
    data.prepare(raw,argv[2],header,progress,stop,3);
    const auto end=Clock::now();
    assert(progress==94 && data.objects.size()==NativeCache::count);
    std::printf("objects=%zu hits=%u direct=%d repaired=%d total=%.3f cache=%.3f\n",
        data.objects.size(),data.hits,int(data.direct),int(data.repaired),
        std::chrono::duration<double>(end-start).count(),std::chrono::duration<double>(end-compile).count());
    assert(data.hits==unsigned(std::stoul(argv[3])));
    assert(data.direct==(data.hits==NativeCache::count));
    raw[0].back()^=1;
    auto reject=[&] {
        NativeCache broken;
        try {broken.prepare(raw,argv[2],header,progress,stop,3); assert(false);}
        catch(const std::runtime_error&) {assert(broken.objects.empty());}
    };
    reject();
    raw[0].back()^=1;
    stop=1;
    reject();
    return 0;
} catch(const std::exception& e) {
    std::fprintf(stderr,"%s\n",e.what());
    return 4;
}
