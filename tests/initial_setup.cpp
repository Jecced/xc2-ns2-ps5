// SPDX-License-Identifier: GPL-3.0-or-later
// 仅在临时目录中用原包链接测试。每次新进程验证磁盘复用。
#include "initial_setup.hpp"
#include "audio_pages.hpp"
#include "nxrt/log.h"
#include <cassert>
#include <chrono>
#include <cstdlib>
#include <cstdio>
namespace nxrt { void logf(LogLevel,const char*,const char*,...) {} }
int main(int argc,char** argv) {
    using namespace xc;
    assert(argc==4 && pack::mount(argv[1]));
    auto start=std::chrono::steady_clock::now();
    const bool audio=pack::load_audio_pages();
    auto mode=pack::start_cache();
    loading::Setup setup(!audio);
    std::printf("mode=%s audio=%d reused=%u steps=%u\n",mode,int(audio),setup.index.reused,setup.count);
    std::fflush(stdout);
    assert(setup.count==std::strtoul(argv[2],nullptr,10));
    setup.run();
    std::printf("elapsed=%.3f failed=%u\n",std::chrono::duration<double>(
        std::chrono::steady_clock::now()-start).count(),setup.failures.load());
    std::fflush(stdout);
    assert(!setup.failures && setup.finished);
    if(auto sys=std::getenv("XC_HOME_TEST")) {
        using art::Result;
        const auto& id=pack::catalog().archive_id;
        const auto& src=setup.art_dir;
        static int tries=0;
        auto register_once=[] { return ++tries==1?-1:0; };
        assert(art::install(sys,src,id,register_once)==Result::declined);
        assert(art::install(sys,src,id,register_once)==Result::registered);
        assert(art::install(sys,src,id,register_once)==Result::unmanaged);
        assert(tries==2);
    }
    assert(pack::IndexPlan{}.jobs.empty());
    assert(pack::load_audio_pages());
    std::vector<uint8_t> data(286024);
    const auto& tree=pack::catalog().images.at(0);
    for (auto site:pack::audio_sites) assert(pack::read(tree,site.name,site.request,data.data(),16384));
    assert(pack::audio_page_hits()==7);
    assert(pack::read(tree,"bf2.ard",15070358752,data.data(),data.size()));
    assert(pack::read(tree,"bf2.ard",4017086608,data.data(),48));
    if (*argv[3]=='0') {
        std::puts("模拟首次启动提交前退出");
        return 0;
    }
    if (*argv[3]=='1') {
        auto stats=pack::finish_cache();
        std::puts(stats.c_str());
        assert(stats.find(" hits=2 ")!=std::string::npos);
    }
}
