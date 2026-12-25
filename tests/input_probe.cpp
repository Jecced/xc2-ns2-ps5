// SPDX-License-Identifier: GPL-3.0-or-later
// 不链接用户的七个库。只验证首启准备的真实依赖，不能替代可玩程序。
#include "initial_setup.hpp"
#include "module_bind.hpp"
#include "paths.hpp"
#ifdef XC_SHADER_TRIAL
#include "shader_trial.hpp"
#endif
#include <cstdio>
#ifdef __PROSPERO__
#include "pathconf.hpp"
extern "C" const char* xc3n2_ps5_writable_root();
#else
#include "nxrt/log.h"
namespace nxrt { void logf(LogLevel,const char*,const char*,...) {} }
#endif

#ifdef XC_COMPILER_TEST
#include "compiler/unit.hpp"
#ifdef XC_PACK_TARGET
#include "compiler/entry_table.hpp"
#endif
#include <chrono>
namespace xc::pack { bool mount_trial(const std::string&,const std::string&); }
#endif
int main(int argc,char** argv) {
    using namespace xc;
#ifdef __PROSPERO__
    const auto* base=xc3n2_ps5_writable_root();
    if(!base || !*base) return 1;
    std::string root=base;
    auto input=host::find_nup(root,true);
#ifdef XC_COMPILER_TEST
#ifdef XC_PACK_TARGET
    root+="/trial-191-pack";
#elif defined(XC_SHADER_TRIAL)
    root+="/trial-191";
#else
    root+="/trial-185";
#endif
    struct stat status{};
    if ((mkdir(root.c_str(),0700) && errno!=EEXIST) ||
        lstat(root.c_str(),&status) || !S_ISDIR(status.st_mode)) return 8;
    if(!std::freopen((root+"/measure.log").c_str(),"a",stderr)) return 8;
    std::setvbuf(stderr,nullptr,_IONBF,0);
#endif
#else
    if(argc!=3) return 1;
    const std::string root=argv[1],input=argv[2];
#endif
#ifdef XC_COMPILER_TEST
    const auto start=std::chrono::steady_clock::now();
    if(input.empty() || !pack::mount_trial(input,root)) return 2;
#else
    if(input.empty() || !pack::mount(input)) return 2;
#endif
    for(unsigned i=0;i<std::size(boot::profiles);i++) {
        const auto& spec=boot::profiles[i];
        std::vector<uint8_t> bytes;
        if(!pack::module(spec.name,bytes) || !boot::compatible(i,bytes)) return 3;
#ifdef XC_COMPILER_TEST
        try {
            auto addrs=compiler::entries(i,bytes);
            std::fprintf(stderr,"module %s entries=%zu\n",spec.name,addrs.size());
#ifdef XC_PACK_TARGET
            {
                std::string err;
                bool hit=false;
                std::vector<char> wrappers;
                if(!compiler::cached(root+"/entries-"+spec.name+".trial",compiler::entry_unit(i,addrs),
                                     wrappers,err,hit)) return 7;
                std::fprintf(stderr,"module %s wrapper-bytes=%zu reused=%d\n",spec.name,wrappers.size(),hit);
            }
#endif
            if(i==3) {
                compiler::Trial test;
                test.directory=root;
                auto r=compiler::lift(i,bytes,test.compile,&test);
                if(addrs.size()!=46 || r.functions!=addrs.size() || test.objects.size()!=r.units) return 7;
                std::fprintf(stderr,"rtld units=%zu traps=%zu hits=%zu\n",r.units,r.traps,test.hits);
            }
        } catch(const std::exception& e) {std::fprintf(stderr,"%s\n",e.what());return 6;}
#endif
        std::fprintf(stderr,"input-check NSO %s bytes=%zu\n",spec.name,bytes.size());
    }
    const auto cache=root+"/shader_cache";
    const bool audio=pack::load_audio_pages();
    pack::start_cache();
#ifdef XC_SHADER_TRIAL
    compiler::ShaderTrial shadersTrial(root,pack::catalog().archive_id);
    bool reuse=shadersTrial.ready();
    if(!reuse && !shadersTrial.begin()) return 9;
    loading::Setup setup(!audio,cache,reuse?nullptr:compiler::ShaderTrial::consume,&shadersTrial);
#else
    loading::Setup setup(!audio,cache);
#endif
    std::fprintf(stderr,"input-check pending=%u\n",setup.count);
    setup.run();
    pack::finish_cache();
#ifdef XC_SHADER_TRIAL
    std::fprintf(stderr,"shader-trial compiled=%u excluded=%u reused=%d\n",
                 shadersTrial.compiled,shadersTrial.rejected,reuse);
    if(!reuse && (setup.failures || !shadersTrial.finish())) return 10;
#endif
    std::fprintf(stderr,"input-check failures=%u records=%u sources=%u embedded=%u\n",
                 setup.failures.load(),setup.stats.records,setup.stats.distinct,setup.stats.embedded);
    if (!setup.finished || setup.failures ||
        !shaders::existing_programs(cache+"/programs.bin") ||
        !art::ready(setup.art_dir,pack::catalog().archive_id)) return 4;
#ifdef XC_COMPILER_TEST
    std::fprintf(stderr,"compiler-only ms=%lld (no guest execution)\n",
                 (long long)std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-start).count());
#else
    std::fprintf(stderr,"input-check complete (no guest code or SPIR-V generated)\n");
#endif
    return 0;
}
