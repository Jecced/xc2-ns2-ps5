// SPDX-License-Identifier: GPL-3.0-or-later
#include "compiler/shader_archive.hpp"
#include <chrono>
#include <cstdio>
namespace xc::pack { bool mount_trial(const std::string&,const std::string&); }
#ifndef __PROSPERO__
extern "C" int LZ4_decompress_safe(const char*,char*,int,int);
namespace nxrt {
bool xc_lz4(const uint8_t* src,size_t size,uint8_t* dst,size_t count) {
    return LZ4_decompress_safe((const char*)src,(char*)dst,size,count)==int(count);
}
}
#endif
int main(int argc,char** argv) try {
    using namespace xc::compiler;
    std::atomic<unsigned> progress{},stop{};
    ShaderArchive result;
    auto start=std::chrono::steady_clock::now();
    if(argc!=4 || !xc::pack::mount_trial(argv[1],argv[2])) return 2;
    const auto& id=xc::pack::catalog().archive_id;
    std::string mode(argv[3]);
    if(mode=="reject") return ShaderArchive::ready(std::string(argv[2])+"/shader-nup-0",id)?3:0;
    stop=1;
    if(result.prepare(argv[2],progress,stop)) return 4;
    stop=0;
    if(!result.prepare(argv[2],progress,stop) || progress!=100 || result.selected.empty()) return 5;
    auto seconds=std::chrono::duration<double>(std::chrono::steady_clock::now()-start).count();
    auto other=id;
    other[0]^=1;
    if(ShaderArchive::ready(result.selected,other)) return 6;
    std::printf("archive shaders compiled=%u reused=%d seconds=%.3f\n",result.compiled,result.reused,seconds);
    if(mode=="cold") return result.compiled==12137 && !result.reused?0:7;
    return mode=="warm" && result.reused && !result.compiled?0:8;
} catch(const std::exception& e) {
    std::fprintf(stderr,"%s\n",e.what());
    return 9;
}
