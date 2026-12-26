// SPDX-License-Identifier: GPL-3.0-or-later
// 仅在临时目录中用原包链接测试。每次新进程验证磁盘复用。
#include "initial_setup.hpp"
#include "home_icon.hpp"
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
    {
        unsigned calls=0;
        std::string dir;
        auto success=[](void* data,std::atomic<unsigned>& progress,const std::atomic<unsigned>& stop) {
            assert(!stop && !progress);
            ++*static_cast<unsigned*>(data);
            return true;
        };
        auto fail=[](void*,std::atomic<unsigned>&,const std::atomic<unsigned>&) {return false;};
        boot::NativeSession session{&calls,fail,success,&dir,
            [](void*,unsigned,const void*,uint32_t,uint64_t,const uint64_t*,uint64_t*){return true;}};
        boot::local_session=&session;
        loading::Setup failed(false,{},nullptr,nullptr,false);
        failed.run();
        assert(failed.blocked() && failed.finished && !calls && !failed.current);
        session.cpu=success;
        loading::Setup no_shaders(false,{},nullptr,nullptr,false);
        no_shaders.run();
        assert(no_shaders.blocked() && no_shaders.finished && calls==2 && no_shaders.current==1);
        dir="test";
        loading::Setup ok(false,{},nullptr,nullptr,false);
        ok.run();
        assert(!ok.blocked() && ok.finished && calls==4 && ok.count==2 &&
               ok.progress[0]==100 && ok.progress[1]==100);
        std::atomic<bool> ready{};
        session.owner=&ready;
        session.inputsReady=&ready;
        session.cpu=[](void* data,std::atomic<unsigned>&,const std::atomic<unsigned>&) {
            static_cast<std::atomic<bool>*>(data)->store(true);
            return true;
        };
        session.shaders=[](void* data,std::atomic<unsigned>&,const std::atomic<unsigned>&) {
            return static_cast<std::atomic<bool>*>(data)->load();
        };
        loading::Setup paired(false,{},nullptr,nullptr,false);
        paired.run();
        assert(paired.paired() && paired.finished && !paired.blocked() && ready &&
               paired.progress[0]==100 && paired.progress[1]==100);
        ready=false;
        dir.clear();
        loading::Setup missing(false,{},nullptr,nullptr,false);
        missing.run();
        assert(missing.finished && missing.blocked() && ready);
        ready=false;
        session.cpu=fail;
        loading::Setup invalid(false,{},nullptr,nullptr,false);
        invalid.run();
        assert(invalid.finished && invalid.blocked() && !ready && invalid.progress[1]==0);
        boot::local_session=nullptr;
    }
    std::vector<uint8_t> metadata,cover;
    assert(pack::read_metadata(metadata) && !art::icon_jpeg(metadata).empty());
    loading::Setup setup(!audio,{},nullptr,nullptr,true,&cover);
    bool rebuild=false;
    for(unsigned i=0;i<setup.count;++i) rebuild|=setup.steps[i]==loading::Step::art;
    assert(rebuild ? cover.empty() : cover.size()==art::dds_size);
    std::printf("cover bytes=%zu\n",cover.size());
    std::printf("mode=%s audio=%d reused=%u steps=%u\n",mode,int(audio),setup.index.reused,setup.count);
    std::fflush(stdout);
    assert(setup.count==std::strtoul(argv[2],nullptr,10));
    setup.run();
    std::printf("elapsed=%.3f failed=%u\n",std::chrono::duration<double>(
        std::chrono::steady_clock::now()-start).count(),setup.failures.load());
    std::fflush(stdout);
    assert(!setup.failures && setup.finished);
    auto stale=pack::catalog().archive_id;
    stale.front()^=1;
    assert(!art::ready(setup.art_dir,stale,&cover) && cover.empty());
    assert(art::ready(setup.art_dir,pack::catalog().archive_id,&cover));
    assert(cover.size()==art::dds_size && !std::memcmp(cover.data(),"DDS ",4));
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
