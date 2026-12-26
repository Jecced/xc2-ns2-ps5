// SPDX-License-Identifier: GPL-3.0-or-later
// 用普通堆代替主机代码区。覆盖正式入口的读取、整体校验、链接、登记、失败清理和销毁顺序。
#define S9_PARSER_ONLY
#include "dump.cpp"
#include "lift_imm.h"
#include "ranges.hpp"
#include "nx_program.hpp"
#include <cassert>
#include <fstream>
extern "C" const char _binary_headers_cpp_start[],_binary_headers_cpp_end[];
namespace xc::pack { bool mount_trial(const std::string&,const std::string&); }
static bool allocated=false,registered=false;
extern "C" const char* xc2_rt_build_stamp(){return "test-host";}
extern "C" void xc2_rt_set_modules(const ModEntry* m,int n) {
    assert(allocated && registered==!m);
    assert(n==(m?7:0));
    registered=m!=nullptr;
}
static int allocate(void*,size_t n,size_t align,void** rw,uintptr_t* rx) {
    assert(n && !allocated && !registered);
    if(posix_memalign(rw,align,n)) return 0;
    *rx=reinterpret_cast<uintptr_t>(*rw);
    allocated=true;
    return 1;
}
static void release(void*,void* rw,size_t) {
    assert(allocated && !registered);
    free(rw);
    allocated=false;
}
int main(int argc,char** argv) try {
    using namespace xc::compiler;
    if(argc!=4 || !xc::pack::mount_trial(argv[1],argv[2])) return 2;
    std::ifstream exports(argv[3]);
    std::vector<std::string> names;
    for(std::string id;exports>>id;) names.emplace_back(id);
    assert(names.size()==27);
    std::vector<GameExport> api;
    for(auto& id:names) api.push_back({id.c_str(),id.data()});
    const std::string prefix(_binary_headers_cpp_start,
        uintptr_t(_binary_headers_cpp_end)-uintptr_t(_binary_headers_cpp_start));
    for(auto pass:{"cancel","wrong","seal","test-host","test-host"}) {
        const bool ok=!std::strcmp(pass,"test-host");
        std::atomic<unsigned> progress{},stop{unsigned(!std::strcmp(pass,"cancel"))};
        auto prepare=[&](nx::Program& program) {
            auto protect=[](void* context,nx::NativeImage::Layout l) {
                assert(allocated && !registered && l.valid() && l.data<l.got && l.got<l.total);
                return std::strcmp(static_cast<const char*>(context),"seal")!=0;
            };
            const auto stats=program.prepare(argv[2],prefix,pass,api,{const_cast<char*>(pass),allocate,release},
                                             progress,stop,titleWorkers,protect);
            assert(stats.functions==110631 && stats.resumes==742 && stats.bytes>0);
            assert(stats.hits==104 && stats.direct && !stats.repaired);
            assert(stats.read_ms>=0 && stats.prepare_ms>=0 && stats.link_ms>=0 && stats.bind_ms>=0);
            std::printf("program read=%.1f prepare=%.1f link=%.1f bind=%.1f ms\n",
                        stats.read_ms,stats.prepare_ms,stats.link_ms,stats.bind_ms);
        };
        try {
            nx::Program session;
            prepare(session);
            assert(ok && registered && allocated && progress==100);
            try { prepare(session); assert(false); }
            catch(const std::runtime_error&) {assert(registered && allocated);}
        } catch(const std::runtime_error& e) {
            if(ok) throw;
            const auto* expected=stop?"invalid program state":!std::strcmp(pass,"seal")?
                "native page protection failed":"module registration failed";
            assert(!std::strcmp(e.what(),expected));
        }
        assert(!registered && !allocated);
    }
    puts("native program lifecycle passed");
    return 0;
} catch(const std::exception& e) {
    std::fprintf(stderr,"%s\n",e.what());
    return 4;
}
