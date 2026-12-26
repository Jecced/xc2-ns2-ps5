// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "package.hpp"
#include "native_session.hpp"
#include "native_pair.hpp"
#include "home_art.hpp"
#include "shader_sources.hpp"
#include <sys/stat.h>
#include "setup_text.hpp"
#include "prompt_cache.hpp"
#include "xc2_nav_mesh.h"
#include <cstring>

namespace xc::loading {
constexpr unsigned buttons=5;
inline std::string button_path() { return pack::cache_base()+".prompts-v1.cache"; }

inline bool prepare_buttons(std::atomic<unsigned>& done,const std::atomic<unsigned>& stop) {
    using namespace xc::prompt;
    Features features{},loaded{};
    auto& id=pack::catalog().archive_id;
    if (!known(id)) return false;
    struct Close { ~Close() { xc2::nav::mesh_shutdown(); } } close;
    xc2::nav::mesh_init(pack::source());
    const char* names[]={"button","font_icon","mnu032_button_icon","mnu314_special_base01",
                         "mnu032_button_push_main"};
    for (size_t i=0;i<buttons;++i) {
        if (stop) return false;
        std::vector<uint8_t> raw;
        if (!xc2::nav::read_archive_file(std::string("/menu/image/")+names[i]+".wilay",raw)) return false;
        for (size_t slot=0;slot<(i==4?8:1);++slot) {
            size_t off=i==4?0x2000+(slot+2)*0xd000:0x1000;
            size_t n=i==4?push_length:lengths[i];
            if (raw.size()<off+n) return false;
            features[i+slot]=identify(raw.data()+off,n);
            if (!features[i+slot].matches(raw.data()+off,n)) return false;
        }
        ++done;
    }
    return !stop && save(button_path(),id,features) && load(button_path(),id,loaded) &&
           std::memcmp(&features,&loaded,sizeof features)==0;
}

// 仅在创建游戏线程前运行，已有缓存按照内容标识复用。每个可选阶段独立回退。
struct Setup {
    pack::IndexPlan index;
    static constexpr auto limit=unsigned(Step::count);
    std::string art_dir,shader_dir;
    shaders::Stats stats{};
    shaders::Sink shader_sink=nullptr;
    void* shader_context=nullptr;
    std::array<Step,limit> steps{};
    unsigned count{};
    std::atomic<unsigned> current{},progress[limit]{},failures{};
    std::atomic<bool> finished{};
    // 生成线程完成校验后只交接一次，上传和回收始终由渲染线程负责。
    std::vector<uint8_t> generated_cover;
    std::atomic<bool> cover_pending{};
    bool wants_cover=false;
    bool take_cover(std::vector<uint8_t>& out) {
        if (!cover_pending.exchange(false,std::memory_order_acquire)) return false;
        out.swap(generated_cover);
        return true;
    }
    boot::NativeSession* session=boot::local_session;
    static constexpr unsigned required=(1u<<unsigned(Step::program))|(1u<<unsigned(Step::graphics));
    bool blocked() const {return (failures.load()&required)!=0;}
    explicit Setup(bool audio_missing,const std::string& cache={},shaders::Sink sink=nullptr,
                   void* context=nullptr,bool optional=true,std::vector<uint8_t>* cover=nullptr)
                   : shader_dir(cache),shader_sink(sink),shader_context(context) {
        if(cover) cover->clear();
        if(optional) {
            wants_cover=cover!=nullptr;
            art_dir=pack::cache_base()+".home";
            if (!art::ready(art_dir,pack::catalog().archive_id,cover)) steps[count++]=Step::art;
        }
        if(session) {
            steps[count++]=Step::program;
            steps[count++]=Step::graphics;
        }
        if(!optional) return;
        if (!index.jobs.empty()) steps[count++]=Step::index;
        if (pack::needs_startup()) steps[count++]=Step::startup;
        if (audio_missing) steps[count++]=Step::audio;
        prompt::Features sig{};
        if (!prompt::load(button_path(),pack::catalog().archive_id,sig)) steps[count++]=Step::buttons;
        if (!session && !cache.empty() && (sink || !shaders::existing_programs(cache+"/programs.bin")))
            steps[count++]=Step::shaders;
    }
    bool run_one(unsigned i) {
        switch (steps[i]) {
        case Step::program:
        case Step::graphics: {
            if(!session || !session->valid()) return false;
            auto fn=steps[i]==Step::program ? session->cpu : session->shaders;
            if(!fn(session->owner,progress[i],index.stop) || index.stop) return false;
            progress[i]=100;
            return steps[i]!=Step::graphics || !session->shaderDirectory->empty();
        }
        case Step::index: index.run(); return index.ok;
        case Step::startup: return pack::prepare_startup(progress[i],index.stop);
        case Step::audio: return pack::prepare_audio(progress[i],index.stop);
        case Step::shaders: {
            struct stat st{};
            if ((mkdir(shader_dir.c_str(),0700) && errno!=EEXIST) ||
                lstat(shader_dir.c_str(),&st) || !S_ISDIR(st.st_mode)) return false;
            std::vector<shaders::Program> programs;
            const auto path=shader_dir+"/programs.bin";
            return shaders::scan(progress[i],index.stop,stats,programs,shader_sink,shader_context) &&
                !index.stop && shaders::write_programs(path,programs) && shaders::existing_programs(path);
        }
        case Step::art: {
            if(!art::build(art_dir,pack::catalog().archive_id,progress[i],index.stop,
                           wants_cover ? &generated_cover : nullptr)) return false;
            if(generated_cover.size()==art::dds_size)
                cover_pending.store(true,std::memory_order_release);
            return true;
        }
        case Step::buttons: return prepare_buttons(progress[i],index.stop);
        default: return false;
        }
    }
    bool paired() const { return session && session->inputsReady; }
    bool paired_at(unsigned i) const {
        return paired() && i<count && i+1<count && steps[i]==Step::program && steps[i+1]==Step::graphics;
    }
    void run() noexcept {
        for (unsigned i=0;i<count && !index.stop;++i) {
            current=i;
            if(paired_at(i)) {
                const unsigned failed=boot::prepare_pair(*session->inputsReady,index.stop,[&](unsigned offset) {
                    return run_one(i+offset);
                });
                if(failed&1) failures.fetch_or(1u<<unsigned(Step::program));
                if(failed&2) failures.fetch_or(1u<<unsigned(Step::graphics));
                if(failed || index.stop) break;
                ++i;
                continue;
            }
            bool ok=false;
            try { ok=run_one(i); } catch (...) {}
            if (!ok) {
                failures.fetch_or(1u<<unsigned(steps[i]));
                if(blocked()) break;
            }
        }
        finished=true;
    }
};
}
