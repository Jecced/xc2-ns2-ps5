// SPDX-License-Identifier: GPL-3.0-or-later
// 在不可执行的堆上逐项检查链接地址。宿主接口仅引用已核对的导出名存储，不执行映像。
#define S9_PARSER_ONLY
#include "dump.cpp"
#include "lift_imm.h"
#include "ranges.hpp"
#include "nx_engine.hpp"
#include "nx_link.hpp"
#include <chrono>
#include <fstream>
#include <iostream>
using namespace xc::compiler::nx;
#if defined(XC_NATIVE_TEST)
static int registered=0;
extern "C" const char* xc2_rt_build_stamp() {return "test-host";}
extern "C" void xc2_rt_set_modules(const ModEntry* modules,int count) {
    if((!modules && count) || (modules && count!=7)) std::abort();
    registered=count;
}
#endif
static int allocate(void*,size_t n,size_t align,void** rw,uintptr_t* rx) {
    if(posix_memalign(rw,align,n)) return 0;
    *rx=reinterpret_cast<uintptr_t>(*rw);
    return 1;
}
static void release(void*,void* rw,size_t){free(rw);}
int main(int argc,char** argv) try {
    if(argc<11) return 2;
    std::ifstream exports(argv[1]);
    std::vector<std::string> names;
    for(std::string id;exports>>id;) names.emplace_back(id);
    std::vector<GameExport> api;
    for(auto& id:names) api.push_back({id.c_str(),id.data()});
    std::vector<std::vector<char>> bytes;
    std::vector<GameLinkObject> inputs;
    for(int i=3;i<argc;++i) {
        std::ifstream file(argv[i],std::ios::binary|std::ios::ate);
        const auto n=file.tellg();
        if(n<64 || n>64*1024*1024) return 3;
        auto& data=bytes.emplace_back(size_t(n));
        if(!file.seekg(0).read(data.data(),n)) return 3;
        inputs.push_back({data.data(),data.size(),argv[i]});
    }
    using Clock=std::chrono::steady_clock;
    const auto start=Clock::now();
    NativeImage image(inputs,api,{nullptr,allocate,release});
    const auto linked=Clock::now();
    bytes.clear();
    EngineModules modules;
    size_t functions=0,pads=0,symbols=0,signedRows=0,moves=0;
    for(unsigned i=0;i<std::size(xc::boot::profiles);++i) {
        std::ifstream in(std::string(argv[2])+"/"+xc::boot::profiles[i].name,std::ios::binary);
        Bytes raw(std::istreambuf_iterator<char>(in),{});
        if(!xc::boot::compatible(i,raw)) return 6;
        auto m=std::make_unique<BoundModule>(i,Nso(raw),image.tables(i),
            [&](const std::string& id){return image.resolve(id);});
        functions+=m->view().nfns;
        symbols+=m->view().nsyms;
        pads+=m->view().nresume;
        const auto& cfi=m->cfi();
        if(!xc::compiler::unwind::restorable(cfi)) return 8;
        for(auto f:cfi.flags) signedRows+=f.signedReturn;
        moves+=cfi.moves.size();
        modules.add(std::move(m));
    }
    if(functions!=110631 || functions!=image.functions() || symbols!=32679 || pads!=1967) return 7;
    if(signedRows!=58670 || moves!=1) return 9;
#if defined(XC_NATIVE_TEST)
    if(modules.publish("test-host") || registered!=7) return 10;
    modules.clear();
    if(registered) return 11;
#endif
    std::printf("linked=%zu pads=%zu owners=%zu symbols=%zu bytes=%zu link=%.3f bind=%.3f\n",
                functions,pads,image.resumes(),symbols,image.bytes(),std::chrono::duration<double>(linked-start).count(),
                std::chrono::duration<double>(Clock::now()-linked).count());
    return 0;
} catch(const std::exception& e) {
    std::cerr<<e.what()<<"\n";
    return 1;
}
