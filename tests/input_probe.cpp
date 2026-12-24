// SPDX-License-Identifier: GPL-3.0-or-later
// 不链接用户的七个库。只验证首启准备的真实依赖，不能替代可玩程序。
#include "initial_setup.hpp"
#include "module_bind.hpp"
#include "paths.hpp"
#include <cstdio>
#ifdef __PROSPERO__
#include "pathconf.hpp"
extern "C" const char* xc3n2_ps5_writable_root();
#else
#include "nxrt/log.h"
namespace nxrt { void logf(LogLevel,const char*,const char*,...) {} }
#endif

int main(int argc,char** argv) {
    using namespace xc;
#ifdef __PROSPERO__
    const auto* base=xc3n2_ps5_writable_root();
    if(!base || !*base) return 1;
    const std::string root=base;
    auto input=host::find_nup(root,true);
#else
    if(argc!=3) return 1;
    const std::string root=argv[1],input=argv[2];
#endif
    if(input.empty() || !pack::mount(input)) return 2;
    for(unsigned i=0;i<std::size(boot::profiles);i++) {
        const auto& spec=boot::profiles[i];
        std::vector<uint8_t> bytes;
        if(!pack::module(spec.name,bytes) || !boot::compatible(i,bytes)) return 3;
        std::fprintf(stderr,"input-check NSO %s bytes=%zu\n",spec.name,bytes.size());
    }
    const auto cache=root+"/shader_cache";
    const bool audio=pack::load_audio_pages();
    pack::start_cache();
    loading::Setup setup(!audio,cache);
    std::fprintf(stderr,"input-check pending=%u\n",setup.count);
    setup.run();
    pack::finish_cache();
    std::fprintf(stderr,"input-check failures=%u records=%u sources=%u embedded=%u\n",
                 setup.failures.load(),setup.stats.records,setup.stats.distinct,setup.stats.embedded);
    if (!setup.finished || setup.failures ||
        !shaders::existing_programs(cache+"/programs.bin") ||
        !art::ready(setup.art_dir,pack::catalog().archive_id)) return 4;
    std::fprintf(stderr,"input-check complete (no guest code or SPIR-V generated)\n");
    return 0;
}
