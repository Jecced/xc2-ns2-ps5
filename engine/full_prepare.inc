// SPDX-License-Identifier: GPL-3.0-or-later
int xc_start_parts(const std::string&,uint64_t,bool,uint64_t,xc::ps5::resume::Parts* = nullptr);
bool xc_save_parts(const std::string&,xc::ps5::resume::Parts = {});
void xc_drop_layouts();
void xc_release_parts();
bool xc_prepare_compute(const ShaderInfo*,const ProgLayout&);

namespace {
struct PartBatch {
    std::mutex lock;
    std::unordered_set<std::string> seen;
    std::atomic<unsigned> vertex{},fragment{},compute{},variants{};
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
    bool build(xc::ps5::full::Program program,bool supplement) {
        const auto* vs=shader_cache().load_stub(hex16(program.vs));
        if(!vs || vs->spirv.empty()) return false;
        if(!program.fs && vs->stage==ShaderStage::Compute) {
            if(supplement) return true;
            const ShaderInfo* stages[6]={nullptr,nullptr,nullptr,nullptr,nullptr,vs};
            auto* pl=prog_layout(stages);
            if(!pl || !pl->layout || !xc_prepare_compute(vs,*pl)) return false;
            ++compute;
            return true;
        }
        GraphicsKey key{};
        key.stage[0]=vs;
        const auto scalar=predict_int_attributes(key);
        if(supplement && !scalar) return true;
        auto* fs=program.fs?shader_cache().load_stub(hex16(program.fs)):nullptr;
        auto* gs=program.gs?shader_cache().load_stub(hex16(program.gs)):nullptr;
        if(vs->stage!=ShaderStage::Vertex ||
           (program.fs && (!fs || fs->stage!=ShaderStage::Fragment || fs->spirv.empty())) ||
           (program.gs && (!gs || gs->stage!=ShaderStage::Geometry || gs->spirv.empty()))) return false;
        const ShaderInfo* stages[6]={vs,fs,gs,nullptr,nullptr,nullptr};
        auto* pl=prog_layout(stages);
        if(!pl || !pl->layout) return false;
        key.stage[1]=fs;
        key.stage[2]=gs;
        RasterKey raster{};
        raster.clamp=0;
        auto prepare=[&](bool extra) {
            StageModules sm{};
            if(!resolve_stage_modules(key,&sm) || !sm.m[0] || (fs && !sm.m[1]) || (gs && !sm.m[2])) return false;
            if(!part(pre_key(sm,*pl,raster),[&]{return build_pre(sm.m[0],sm.m[2],*pl,raster);},
                     extra?variants:vertex)) return false;
            return extra || !fs || part(fs_key(sm,*pl),[&]{return build_fs(sm.m[1],*pl);},fragment);
        };
        if(!supplement && !prepare(false)) return false;
        if(!scalar) return true;
        if(key.attr_count) {
            key.attr_count=0;
            if(!prepare(true)) return false;
        }
        return xc::ps5::vertex_variants(scalar,[&](uint32_t slots,uint32_t sign){
            xc_vertex_slots(key,slots,sign);
            return prepare(true);
        });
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
    const auto previous=schema(source,prepare_key(groups));
    const auto key=variant_schema(previous);
    xc::ps5::resume::Parts cursor{};
    const int reuse=xc_start_parts(path,key,false,previous,&cursor);
    if(reuse<0) NXLOG_W("package","shader parts skipped: cache unavailable or disabled");
    const bool supplement=reuse==2;
    if(reuse!=0 && !supplement && reuse!=3) return;
    work.done=cursor.done;
    work.resumed=cursor.done;
    if(cursor.done) NXLOG_I("package","shader parts resume_cursor=%u",cursor.done);
    std::vector<xc::ps5::full::Program> programs;
    if(!xc::ps5::full::read(dir,programs)) {
        NXLOG_W("package","shader parts invalid manifest");
        return;
    }
    work.supplement=supplement;
    work.compiling=true;
    NXLOG_I("package","shader parts reuse=0 groups=%u singles=%u modules=%u jobs=%u supplement=%d",groups,singles,modules,jobs,int(supplement));
    std::atomic<unsigned> failed{};
    unsigned pre=cursor.pre,fs=cursor.fs,cs=cursor.cs,extra=cursor.extra;
    {
        xc::ps5::full::Workers workers;
        NXLOG_I("package","shader workers=%u singles_workers=%u persistent=1",workers.size(),std::min(2u,workers.size()));
        for(unsigned base=cursor.done;base<jobs && !work.cancel && !failed;base=batch_end(base)) {
            const unsigned end=batch_end(base);
            std::atomic<unsigned> next{base};
            PartBatch parts;
            auto run=[&]() noexcept {
                set_compile_thread_priority(false);
                while(!work.cancel) {
                    unsigned i=next++;
                    if(i>=end) return;
                    bool ok=false;
                    try { ok=parts.build(programs[i],supplement); } catch(...) {}
                    if(!ok && failed++<4) NXLOG_W("package","shader part failed job=%u",i);
                    ++work.done;
                }
            };
            workers.run(run,base<singles?2:4);
            pre+=parts.vertex.load();
            fs+=parts.fragment.load();
            cs+=parts.compute.load();
            extra+=parts.variants.load();
            // 本批没有未完成的句柄使用者。先清除所有指针键，再释放反射和中间代码。
            module_cache_clear();
            xc_drop_layouts();
            {
                std::lock_guard<std::mutex> lk(g_pred_mu);
                g_pred_cache.clear();
            }
            shader_cache().xc_drop_boot_stubs();
            if(work.trim && (end<=singles || end%2048==0)) work.trim();
            if(!supplement && !failed && !work.cancel && end<jobs && (end<=singles || end%2048==0)) {
                if(!xc_save_parts(path,{end,pre,fs,cs,extra}))
                    NXLOG_W("package","shader parts checkpoint unavailable done=%u",end);
            }
            if(end<=singles || end%512==0 || end==jobs || failed) {
                NXLOG_I("package","shader batch done=%u/%u failed=%u pre=%u fs=%u cs=%u ms=%.0f",
                    work.done.load(),jobs,failed.load(),pre,fs,cs,ms_since(start));
                nxrt::log_flush();
            }
        }
    }
    const bool complete=!work.cancel && !failed && work.done==jobs && extra &&
                        (supplement || (cs==33 && pre && fs));
    NXLOG_I("package","shader variant pass supplement=%d built=%u complete=%d",int(supplement),extra,int(complete));
    std::vector<xc::ps5::full::Program>().swap(programs);
    const bool saved=complete && xc_save_parts(path);
    xc_release_parts();
    if(work.trim) work.trim();
    if((saved || supplement) && !work.cancel) {
        const int restored=xc_start_parts(path,key,true,saved?0:previous);
        NXLOG_I("package","shader parts compact restored=%d",restored);
    }
    NXLOG_I("package","shader parts finished=%d saved=%d cancelled=%d failed=%u elapsed_ms=%.0f",
            int(complete),int(saved),int(work.cancel.load()),failed.load(),ms_since(start));
    nxrt::log_flush();
}
