// SPDX-License-Identifier: GPL-3.0-or-later
// 仅在游戏线程和精确队列启动之前运行。候选用于填充驱动缓存，永不冒充玩家记录。
void xc_drop_layouts();
bool xc_forecast_enabled();
static bool xc_forecast_cold=false;
static std::unordered_set<uint64_t> xc_forecast_keys;

void xc_prepare_predictions(xc::ps5::full::Work& work) {
    namespace pred=xc::ps5::predict;
    namespace full=xc::ps5::full;
    auto* session=xc::boot::local_session;
    if(work.cancel || !session || !session->valid() || session->shaderDirectory->empty() ||
       !shader_cache().is_open() || !shader_cache().xc_stubs_empty() || !xc_forecast_enabled() ||
       !nxrt::config_get_bool("nvn","prewarm",true) || !nxrt::config_get_bool("nvn","prewarm_boot",true)) return;
    const auto& dir=*session->shaderDirectory;
    if(std::filesystem::path(shader_cache().dir()).parent_path()!=dir) return;
    auto& ledger=xc::ps5::resume::ledger;
    std::ifstream source(dir+"/source.bin",std::ios::binary);
    auto id=full::schema(source,"forecast-v1");
    if(!id) return;
    auto revision=xc::ps5::resume::mix(id,xc::ps5::seed::states,sizeof xc::ps5::seed::states);
    for(const auto& r:xc::ps5::seed::recipes)
        revision=xc::ps5::resume::mix(revision,&r,offsetof(xc::ps5::seed::Recipe,state)+sizeof r.state);
    const bool ready=ledger.open(dir,id,revision,xc::ps5::snapshot_ready.load());
    xc_forecast_keys.clear();
    if(ledger.rows.size()>2) xc_forecast_keys.insert(ledger.rows.begin()+2,ledger.rows.end());
    if(ready) {
        NXLOG_I("package","pipeline forecast reuse=1 built=%zu",xc_forecast_keys.size());
        return;
    }
    const auto start=std::chrono::steady_clock::now();
    std::vector<full::Program> programs;
    if(!full::read(dir,programs)) return;
    pred::Model model;
    std::map<std::pair<uint64_t,bool>,pred::Interface> signatures;
    auto inspect=[&](uint64_t id,bool vertex) {
        if(!id) return pred::Interface{};
        auto [it,add]=signatures.try_emplace({id,vertex});
        if(add) {
            if(auto* info=shader_cache().load_stub(hex16(id)))
                it->second=pred::inspect(info->spirv,vertex);
            if(signatures.size()%128==0) shader_cache().xc_drop_boot_stubs();
        }
        return it->second;
    };
    struct Candidate { pred::Program stages; unsigned state; };
    std::vector<Candidate> queue;
    for(const auto& r:xc::ps5::seed::recipes) {
        if(work.cancel) break;
        model.learn(r,inspect(r.stages[0],true),inspect(r.stages[1],false));
    }
    for(auto g:programs) {
        if(work.cancel) break;
        if(!g.fs || g.gs) continue;
        pred::Program p{g.vs,g.fs,g.gs};
        for(auto id:model.variants(p,inspect(g.vs,true),inspect(g.fs,false))) queue.push_back({p,id});
    }
    shader_cache().xc_drop_boot_stubs();
    if(work.cancel || queue.empty()) return;
    auto record=[](const Candidate& item) {
        Rec r{};
        std::memcpy(r.h,item.stages.data(),sizeof r.h);
        std::memcpy(r.rest,&xc::ps5::seed::states[item.state],sizeof r.rest);
        return r;
    };
    const auto total=queue.size();
    std::erase_if(queue,[&](const Candidate& item){return xc_forecast_keys.count(digest_of(record(item)));});
    NXLOG_I("package","pipeline forecast reuse=0 total=%zu resumed=%zu remaining=%zu",total,total-queue.size(),queue.size());
    if(queue.empty()) {
        ledger.prepare(xc_forecast_keys,true);
        ledger.write(dir+"/pipeline_cache.bin.xc2-v1");
        return;
    }
    xc_forecast_cold=true;
    work.pred_total=unsigned(queue.size());
    work.predicting=true;
    NXLOG_I("package","pipeline forecast programs=%zu known=%zu candidates=%zu",programs.size(),model.seen.size(),queue.size());
    full::Workers workers(2);
    for(unsigned base=0;base<queue.size() && !work.cancel;base+=128) {
        const auto end=std::min(base+128,unsigned(queue.size()));
        std::atomic<unsigned> next{base};
        std::array<uint64_t,128> finished{};
        auto run=[&]() noexcept {
            set_compile_thread_priority(false);
            while(!work.cancel) {
                unsigned i=next++;
                if(i>=end) return;
                try {
                    auto r=record(queue[i]);
                    GraphicsKey k{};
                    const ProgLayout* pl=nullptr;
                    if(stub_key(r,k,pl) && pl && pl->layout) {
                        if(auto pipe=build_graphics_pipeline(k,*pl)) {
                            vkDestroyPipeline(vkdev(),pipe,nullptr);
                            finished[i-base]=digest_of(r);
                        }
                    }
                } catch(...) {}
                if(!finished[i-base]) ++work.pred_failed;
                ++work.pred_done;
            }
        };
        workers.run(run,3);
        // 所有任务已归队，先释放以指针为键的缓存，再释放反射对象。
        module_cache_clear();
        xc_drop_layouts();
        shader_cache().xc_drop_boot_stubs();
        for(auto hash:finished) if(hash) xc_forecast_keys.insert(hash);
        if(work.trim && (end%1024==0 || end==queue.size())) work.trim();
        if(end%2048==0 || end==queue.size() || work.cancel) {
            ledger.prepare(xc_forecast_keys,!work.cancel && !work.pred_failed && work.pred_done==queue.size());
            pipeline_cache_save();
        }
        if(end%1024==0 || end==queue.size()) {
            NXLOG_I("package","pipeline forecast done=%u/%u failed=%u elapsed_ms=%.0f",work.pred_done.load(),
                work.pred_total.load(),work.pred_failed.load(),
                std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count());
            nxrt::log_flush();
        }
    }
}
