// SPDX-License-Identifier: GPL-3.0-or-later
// 与主机相同进程、相同原包和缓存根目录。只核对编译产物，不装载或执行来宾。
#include "compiler/nx_cache.hpp"
#include "compiler/shader_archive.hpp"
#include "native_pair.hpp"
#include <cassert>
#include <chrono>
#include <cstdio>
extern "C" const char _binary_headers_cpp_start[],_binary_headers_cpp_end[];
extern "C" int LZ4_decompress_safe(const char*,char*,int,int);
namespace nxrt {
bool xc_lz4(const uint8_t* src,size_t size,uint8_t* dst,size_t count) {
    return LZ4_decompress_safe((const char*)src,(char*)dst,size,count)==int(count);
}
}
namespace xc::pack {bool mount_trial(const std::string&,const std::string&);}
int main(int argc,char** argv) try {
    using namespace xc::compiler;
    using Clock=std::chrono::steady_clock;
    const auto start=Clock::now();
    if(argc!=4 || !xc::pack::mount_trial(argv[1],argv[2])) return 2;
    const std::string mode(argv[3]);
    if(mode!="cold" && mode!="warm" && mode!="invalid") return 3;
    const size_t n=uintptr_t(_binary_headers_cpp_end)-uintptr_t(_binary_headers_cpp_start);
    if(!n || n>(8u<<20)) return 4;
    std::string header(_binary_headers_cpp_start,n);
    NativeCache data;
    ShaderArchive shaders;
    std::atomic<bool> ready{},called{};
    std::atomic<unsigned> progress[2]{},stop{};
    const auto result=xc::boot::prepare_pair(ready,stop,[&](unsigned i) {
        try {
            if(i) {
                called=true;
                return shaders.prepare(argv[2],progress[i],stop);
            }
            auto raw=read_inputs(stop);
            if(mode=="invalid") raw[0].back()^=1;
            data.prepare(raw,argv[2],header,progress[i],stop,titleWorkers,&ready);
            return data.objects.size()==NativeCache::count;
        } catch(const std::exception& e) {
            std::fprintf(stderr,"stage %u: %s\n",i,e.what());
            return false;
        }
    });
    if(mode=="invalid") return result==3 && !ready && !called && stop?0:5;
    const bool warm=mode=="warm";
    const auto duration=std::chrono::duration<double>(Clock::now()-start).count();
    std::printf("result=%u cpu=%zu hits=%u shader=%u reused=%d seconds=%.3f\n",
        result,data.objects.size(),data.hits,shaders.compiled,int(shaders.reused),duration);
    assert(result==0 && !stop && ready && called && progress[0]==94 && progress[1]==100);
    assert(data.direct==warm && data.hits==(warm?NativeCache::count:0) && !data.repaired);
    assert(shaders.reused==warm && shaders.compiled==(warm?0:12137));
    return 0;
} catch(const std::exception& e) {
    std::fprintf(stderr,"%s\n",e.what());
    return 6;
}
