// SPDX-License-Identifier: GPL-3.0-or-later
#include "shader_sources.hpp"
#include "package.hpp"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <cstdlib>
int main(int argc,char** argv) {
    using namespace xc::shaders;
    assert(argc==4 && xc::pack::mount(argv[1]));
    std::atomic<unsigned> stop{1},progress{};
    Stats stats;
    std::vector<Program> programs;
    assert(!scan(progress,stop,stats,programs));
    stop=0;
    auto keys=std::fopen(argv[3],"wx");
    assert(keys);
    auto sink=[](uint64_t id,const uint8_t*,size_t len,const uint8_t*,void* f) {
        return len && std::fprintf((FILE*)f,"%016llx\n",(unsigned long long)id)==17;
    };
    bool ok=scan(progress,stop,stats,programs,sink,keys);
    std::fclose(keys);
    std::fprintf(stderr,"records=%u sources=%u main=%u programs=%zu progress=%u\n",
                 stats.records,stats.distinct,stats.embedded,programs.size(),progress.load());
    assert(ok && write_programs(argv[2],programs) && existing_programs(argv[2]));
}
