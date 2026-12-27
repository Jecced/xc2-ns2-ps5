// SPDX-License-Identifier: GPL-3.0-or-later
int xc_start_parts(const std::string&,uint64_t,bool);
bool xc_save_parts(const std::string&);
void xc_drop_layouts();
void xc_release_parts();
bool xc_prepare_compute(const ShaderInfo*,const ProgLayout&);

namespace {
struct PartBatch {
    std::mutex lock;
    std::unordered_set<std::string> seen;
    std::atomic<unsigned> vertex{},fragment{},compute{};
    template<class Build>
    bool part(std::string key,Build make,std::atomic<unsigned>& counter) {
        {
            std::lock_guard<std::mutex> lk(lock);
            if(!seen.insert(std::move(key)).second) return true;
        }
        // 任一认领者失败都会阻止整份快照发布。真实绘制时仍能按需编译。
        auto pipe=make();
        if(!pipe) return false;
        vkDestroyPipeline(vkdev(),pipe,nullptr);
        ++counter;
        return true;
    }
    bool build(xc::ps5::full::Program program) {
        const auto* vs=shader_cache().load_stub(hex16(program.vs));
        if(!vs || vs->spirv.empty()) return false;
        if(!program.fs && vs->stage==ShaderStage::Compute) {
            const ShaderInfo* stages[6]={nullptr,nullptr,nullptr,nullptr,nullptr,vs};
            auto* pl=prog_layout(stages);
            if(!pl || !pl->layout || !xc_prepare_compute(vs,*pl)) return false;
            ++compute;
            return true;
        }
        auto* fs=program.fs?shader_cache().load_stub(hex16(program.fs)):nullptr;
        auto* gs=program.gs?shader_cache().load_stub(hex16(program.gs)):nullptr;
        if(vs->stage!=ShaderStage::Vertex ||
           (program.fs && (!fs || fs->stage!=ShaderStage::Fragment || fs->spirv.empty())) ||
           (program.gs && (!gs || gs->stage!=ShaderStage::Geometry || gs->spirv.empty()))) return false;
        const ShaderInfo* stages[6]={vs,fs,gs,nullptr,nullptr,nullptr};
        auto* pl=prog_layout(stages);
        if(!pl || !pl->layout) return false;
        GraphicsKey key{};
        key.stage[0]=vs;
        key.stage[1]=fs;
        key.stage[2]=gs;
        predict_int_attributes(key);
        StageModules sm{};
        if(!resolve_stage_modules(key,&sm) || !sm.m[0] || (fs && !sm.m[1]) || (gs && !sm.m[2])) return false;
        RasterKey raster{};
        raster.clamp=0;
        if(!part(pre_key(sm,*pl,raster),[&]{return build_pre(sm.m[0],sm.m[2],*pl,raster);},vertex)) return false;
        return !fs || part(fs_key(sm,*pl),[&]{return build_fs(sm.m[1],*pl);},fragment);
    }
};
}
void xc_prepare_all(xc::ps5::full::Work& work) {
    using namespace xc::ps5::full;
    if(!device().features().graphics_pipeline_library || !shader_cache().is_open() ||
       !shader_cache().xc_stubs_empty()) {
        NXLOG_W("package","shader parts unavailable before boot");
        return;
    }
    const auto start=Clock::now();
    const auto dir=std::filesystem::path(shader_cache().dir()).parent_path().string();
    const auto path=dir+"/shader_parts.bin.xc2-v1";
    std::ifstream source(dir+"/source.bin",std::ios::binary);
    const auto key=schema(source,prepare_key(groups));
    const int reuse=xc_start_parts(path,key,false);
    if(reuse<0) NXLOG_W("package","shader parts skipped: cache unavailable or disabled");
    if(reuse!=0) return;
    std::vector<xc::ps5::full::Program> programs;
    if(!xc::ps5::full::read(dir,programs)) {
        NXLOG_W("package","shader parts invalid manifest");
        return;
    }
    work.compiling=true;
    NXLOG_I("package","shader parts reuse=0 groups=%u singles=%u modules=%u jobs=%u",groups,singles,modules,jobs);
    std::atomic<unsigned> failed{};
    unsigned pre=0,fs=0,cs=0;
    {
        xc::ps5::full::Workers workers;
        NXLOG_I("package","shader workers=%u singles_workers=%u persistent=1",workers.size(),std::min(2u,workers.size()));
        for(unsigned base=0;base<jobs && !work.cancel && !failed;base=batch_end(base)) {
            const unsigned end=batch_end(base);
            std::atomic<unsigned> next{base};
            PartBatch parts;
            auto run=[&]() noexcept {
                set_compile_thread_priority(false);
                while(!work.cancel) {
                    unsigned i=next++;
                    if(i>=end) return;
                    bool ok=false;
                    try { ok=parts.build(programs[i]); } catch(...) {}
                    if(!ok && failed++<4) NXLOG_W("package","shader part failed job=%u",i);
                    ++work.done;
                }
            };
            workers.run(run,base<singles?2:4);
            pre+=parts.vertex.load();
            fs+=parts.fragment.load();
            cs+=parts.compute.load();
            // 本批没有未完成的句柄使用者。先清除所有指针键，再释放反射和中间代码。
            module_cache_clear();
            xc_drop_layouts();
            {
                std::lock_guard<std::mutex> lk(g_pred_mu);
                g_pred_cache.clear();
            }
            shader_cache().xc_drop_boot_stubs();
            if(work.trim && (end<=singles || end%2048==0)) work.trim();
            if(end<=singles || end%512==0 || end==jobs || failed) {
                NXLOG_I("package","shader batch done=%u/%u failed=%u pre=%u fs=%u cs=%u ms=%.0f",
                    work.done.load(),jobs,failed.load(),pre,fs,cs,ms_since(start));
                nxrt::log_flush();
            }
        }
    }
    bool complete=!work.cancel && !failed && work.done==jobs && cs==33 && pre && fs;
    std::vector<xc::ps5::full::Program>().swap(programs);
    const bool saved=complete && xc_save_parts(path);
    xc_release_parts();
    if(work.trim) work.trim();
    if(saved && !work.cancel) {
        const int restored=xc_start_parts(path,key,true);
        NXLOG_I("package","shader parts compact restored=%d",restored);
    }
    NXLOG_I("package","shader parts finished=%d saved=%d cancelled=%d failed=%u elapsed_ms=%.0f",
            int(complete),int(saved),int(work.cancel.load()),failed.load(),ms_since(start));
    nxrt::log_flush();
}
