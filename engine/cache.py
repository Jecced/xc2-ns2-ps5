"""把 PS5 版本化缓存接到 NVN 的实际加载、保存和预热路径。"""


def memory_log(s, once):
    # 导入的游戏内存与原页共享，导入范围可重叠。单列映射量，避免当作额外物理占用。
    s = once(s, '#include "nvn_pool_policy.h"', '#include "nvn_pool_policy.h"\n#include <vk_mem_alloc.h>\n#include <ps5platform/heap.h>')
    # 当前 RADV 把同一计数填入两个堆字段，APU 路径又相加。只纠正展示，不改驱动预算策略。
    s = once(s, "VramLiveInfo vram_live_info_impl() {", """
extern "C" void radv_ps5_winsys_heap_usage(uint64_t*, uint64_t*, uint64_t*) __attribute__((weak));
VramLiveInfo vram_live_info_impl(bool report = false) {""")
    s = once(s, "                out.vram_used_mb = used >> 20;", """
                if (radv_ps5_winsys_heap_usage) {
                    uint64_t pool=0, available=0, driver=0;
                    radv_ps5_winsys_heap_usage(&pool,&available,&driver);
                    if (report) {
                        struct ps5_heap_stats heap{};
                        ps5_heap_stats(&heap);
                        NXLOG_I(kTag, "host heap mapped_mib=%llu peak_mib=%llu segments=%u arenas=%u libc_fallbacks=%llu",
                            (unsigned long long)(heap.mapped_bytes>>20),(unsigned long long)(heap.peak_bytes>>20),
                            heap.segments,heap.arenas,heap.libc_fallbacks);
                        NXLOG_I(kTag, "RADV driver_kib=%llu vk_heap_usage_kib=%llu direct_pool_mib=%llu available_range_mib=%llu",
                            (unsigned long long)(driver>>10),(unsigned long long)(used>>10),
                            (unsigned long long)(pool>>20),(unsigned long long)(available>>20));
                    }
                    used=driver;
                }
                out.vram_used_mb = used >> 20;""")
    return once(s, "    const VramLiveInfo vi = vram_live_info_impl();", """
    const VramLiveInfo vi = vram_live_info_impl(true);
    VmaTotalStatistics stats{};
    vmaCalculateStatistics(device().allocator(), &stats);
    const auto& mem=stats.total.statistics;
    const auto textures=device().stream_texture_pool_stats();
    NXLOG_I(kTag, "VMA stats blocks=%u allocations=%u used_mib=%llu stream_mib=%llu reserved_mib=%llu host_import_mib=%lld stream_blocks=%llu",
        mem.blockCount,mem.allocationCount,(unsigned long long)(mem.allocationBytes>>20),
        (unsigned long long)(textures.bytes>>20),(unsigned long long)(mem.blockBytes>>20),
        (long long)(vk_gauge_memory_bytes().get()>>20),(unsigned long long)textures.blocks);""")


def pool(s, once):
    # PS5 对每个独立的 thread_local 都要执行一次 __emutls_get_address。
    # 合并同一线程的版本号和表，保留上游的注册锁、失效检查和地址界限。
    return once(s, """    thread_local uint64_t c_gen = ~0ull;
    thread_local Hit c_hit[kWays];""", """    struct PoolCache {
        uint64_t generation = ~0ull;
        Hit hits[kWays]{};
    };
    static thread_local PoolCache local_pool;
    auto& c_gen = local_pool.generation;
    auto& c_hit = local_pool.hits;""")


def pipeline(s, once, section):
    # 驱动缓存是否被实际接受，以 Vulkan 创建结果为准。禁用保存时不在每次启动都阻塞。
    # 启动编译与绘制共用计算程序的子组和健壮性设置，启动时不占用运行期句柄表。
    compute = 'VkPipeline compute_pipeline(const ShaderInfo* cs, const ProgLayout& layout) {'
    begin = s.index('    VkShaderModule m = shader_module(cs);',s.index(compute))
    call = '        const VkResult cr = create_compute_pipeline_tracked(vkdev(), g_cache, &ci, &pipe);'
    setup = s[begin:s.index(call,begin)]
    s = once(s, call, call.replace('g_cache,','xc_parts_ready ? g_gpl_cache : g_cache,'))
    s = once(s, compute, '''bool xc_prepare_compute(const ShaderInfo* cs, const ProgLayout& layout) {
''' + setup + '''        auto result=create_compute_pipeline_tracked(vkdev(),g_gpl_cache,&ci,&pipe);
        if(result!=VK_SUCCESS || !pipe) return false;
        vkDestroyPipeline(vkdev(),pipe,nullptr);
        return true;
    }
    return false;
}

''' + compute)
    # 布局销毁必须与退出时一致，但不会销毁全局纹理池。
    begin = s.index('    g_layouts.clear();',s.index('void pipeline_shutdown() {'))
    release = s[begin:s.index('    pool_sets_shutdown();',begin)]
    s = once(s, release, '    xc_drop_layouts();\n')
    s = once(s, 'void pipeline_shutdown() {', '''void xc_drop_layouts() {
    std::lock_guard<std::mutex> lk(g_layout_mu);
    g_layout_gen.fetch_add(1,std::memory_order_relaxed);
    VkDevice d=vkdev();
''' + release + '''}
void pipeline_shutdown() {
    xc_parts_ready=false;''')
    anchor = 'VkPipelineCache pipeline_cache_handle() {'
    s = once(s, anchor, '#include "parts_cache.inc"\n' + anchor)
    s = once(s, anchor, '''bool xc_cold_cache() {
    ensure_cache();
    return g_cache && !g_cache_path.empty() && g_cache_save_on.load() && !xc::ps5::snapshot_ready.load();
}

''' + anchor)
    s = '#include <nmmintrin.h>\n#include "pipeline.hpp"\n#include "pipeline_resume.hpp"\n' + s
    # 只选择本进程的查找桶，命中后仍逐字节比较整份状态。磁盘键格式不变。
    s = section(s, "// Word by word:", "\n}\n", """
uint64_t GraphicsKey::hash() const {
    static_assert(sizeof(GraphicsKey)%8==0);
    const auto* bytes=reinterpret_cast<const uint8_t*>(this);
    constexpr size_t half=(sizeof(GraphicsKey)/16)*8;
    uint64_t a=0, b=1;
    for (size_t pos=0;pos<half;pos+=8) {
        uint64_t x,y;
        std::memcpy(&x,bytes+pos,8);
        std::memcpy(&y,bytes+pos+half,8);
        a=_mm_crc32_u64(a,x);
        b=_mm_crc32_u64(b,y);
    }
    if constexpr (sizeof(GraphicsKey)%16) {
        uint64_t tail;
        std::memcpy(&tail,bytes+half*2,8);
        b=_mm_crc32_u64(b,tail);
    }
    return (a<<32) | (b ^ (a*0x9e3779b1u & 0xffffffffu));""")
    s = once(s, 'std::string g_cache_path;', '''std::string g_cache_path;
xc::ps5::PipelineKey xc_key;''')
    s = section(s, "    std::vector<char> data;\n    if (!g_cache_path.empty())", "    g_cache_big.store", """
    if (!g_cache_path.empty()) g_cache_path += ".xc2-v1";
    VkPhysicalDeviceProperties props{};
    vkGetPhysicalDeviceProperties(device().physical(),&props);
    static_assert(sizeof(VkPipelineCacheHeaderVersionOne)==sizeof(xc::ps5::PipelineHeader));
    xc_key.header.vendor=props.vendorID;
    xc_key.header.device=props.deviceID;
    xc_key.driver=props.driverVersion;
    std::memcpy(xc_key.header.uuid.data(),props.pipelineCacheUUID,VK_UUID_SIZE);
    std::unique_ptr<uint8_t[]> bytes;
    auto data=xc_key.restore(g_cache_path.c_str(),bytes);
    xc::ps5::snapshot_ready=false;
""")
    s = once(s, """        vkCreatePipelineCache(vkdev(), &ci, nullptr, &g_cache);
    } else if (!data.empty()) {""", """        g_cache=VK_NULL_HANDLE;
        if (vkCreatePipelineCache(vkdev(), &ci, nullptr, &g_cache)!=VK_SUCCESS) {
            g_cache=VK_NULL_HANDLE;
            xc::ps5::cache_status="驱动不可用";
        } else xc::ps5::cache_status="驱动拒绝，重建";
        g_cache_big.store(false);
    } else if (!data.empty()) {
        xc::ps5::snapshot_ready=true;
        xc::ps5::cache_status="载入成功";""")
    return section(s, "    NXFT(\"pipe.cache.save\");", "\n}\n\n}  // namespace", """
    NXFT("pipe.cache.save");
    std::lock_guard<std::mutex> save_lk(g_save_mu);
    std::unique_ptr<uint8_t[]> data;
    xc::ps5::PipelineKey key;
    size_t n=0;
    std::string path;
    {
        std::unique_lock<std::shared_mutex> lk(g_cache_rw_mu);
        if (!g_cache || !g_cache_dirty.load() || !g_cache_save_on.load()) return;
        if (vkGetPipelineCacheData(vkdev(),g_cache,&n,nullptr)!=VK_SUCCESS ||
            n<sizeof(xc::ps5::PipelineHeader) || n>xc::ps5::cache_limit) {
            xc::ps5::cache_status="缓存大小异常";
            return;
        }
        data.reset(new(std::nothrow) uint8_t[n]);
        if (!data) { xc::ps5::cache_status="内存不足"; return; }
        const size_t capacity=n;
        if (vkGetPipelineCacheData(vkdev(),g_cache,&n,data.get())!=VK_SUCCESS || n>capacity) {
            xc::ps5::cache_status="快照失败";
            return;
        }
        path=g_cache_path;
        key=xc_key;
        g_cache_dirty.store(false);
        g_new_since_save.store(0);
    }
    // 慢速校验和落盘不占用管线编译锁。失败时保留旧文件并允许下次保存。
    if (key.persist(path.c_str(),{data.get(),n})==xc::WriteResult::failed) {
        xc::ps5::snapshot_ready=false;
        g_new_since_save.fetch_add(3000);
        g_cache_dirty.store(true);
        xc::ps5::cache_status="写入失败";
        return;
    }
    xc::ps5::resume::ledger.write(path);
    g_cache_big.store(n>=(64u<<20));
    xc::ps5::snapshot_ready=true;
    xc::ps5::cache_status="已保存";""")


def first_use(s, once):
    s = '#include "pipeline_resume.hpp"\n#include "full_prepare.hpp"\n#include "nxrt/log.h"\n#include "first_use.hpp"\n#include "scene.hpp"\n' + s
    s = once(s, 'void gpl_shutdown() {', '#include "full_prepare.inc"\nvoid gpl_shutdown() {')
    s = once(s, '    g_enabled = config_get_bool("nvn", "gpl", true) && device().features().graphics_pipeline_library;', '''
    const bool full=config_get_bool("nvn","gpl",true);
    const bool support=device().features().graphics_pipeline_library;
    const bool limited=xc::ps5::use_parts(full,support,xc::ps5::fast_link.load(),
        config_get_bool("ps5","first_use_parts",true));
    xc::ps5::first_use=limited;
    g_enabled=(full && support) || limited;''')
    s = once(s, '    g_on.store(g_enabled, std::memory_order_release);', '''
    if (limited) {
        g_lto=g_retain=false;
        g_cold=true;
        g_up_mode=UpMode::Off;
        NXLOG_I(kTag,"PS5 first-use parts: scene preview, exact priority, no skipped draws, 64 jobs, 384 parts");
    }
    g_on.store(g_enabled, std::memory_order_release);''')
    s = once(s, 'const int64_t want = config_get_int("nvn", "gpl_threads",',
             'const int64_t want = limited ? (hw>=6 ? 2 : 1) : config_get_int("nvn", "gpl_threads",')
    # 预热文件的旧组合已经由整管线工作线程负责，避免整张表重复提交。
    anchor = 'void gpl_prebuild(std::function<bool(GraphicsKey&, const ProgLayout*&)> resolve, bool front) {'
    s = once(s, anchor, anchor + '\n    if (xc::ps5::first_use) return;')
    s = once(s, '    g_rasters.push_back(r);', '''    if (xc::ps5::first_use) {
        if (g_rasters.size()<3) g_rasters.push_back(r);
        return;
    }
    g_rasters.push_back(r);''')
    # 只有同步链接的四个部件可以临时超出常驻表。先在锁内处理命中及在途工作，
    # 仅缺失时由本次链接持有新对象。后台任务和保留句柄的异步升级不借用它们。
    s = once(s, 'VkPipeline get_part(const std::string& key, bool render, const std::function<VkPipeline()>& build) {',
             '''VkPipeline get_part(const std::string& key, bool render, const std::function<VkPipeline()>& build,
                    VkPipeline* temporary=nullptr) {''')
    s = once(s, '    Entry& e = g_libs[key];', '''    if (xc::ps5::first_use && g_libs.size()>=xc::ps5::part_limit) {
        if(!render || !temporary || g_stop || g_up_mode!=UpMode::Off) return VK_NULL_HANDLE;
        lk.unlock();
        const auto start=Clock::now();
        *temporary=build();
        const double elapsed=ms_since(start);
        lk.lock();
        ++g_stats.parts_at_draw;
        g_stats.draw_part_ms+=elapsed;
        static unsigned temporary_count=0;
        const auto count=++temporary_count;
        if(count==1 || count%128==0) {
            lk.unlock();
            NXLOG_I(kTag,"bounded link temporary=%u",count);
        }
        return *temporary;
    }
    Entry& e = g_libs[key];''')
    # 演出期间在程序设定时就准备，实际绑定后将未开始的工作提到热队列，不重复提交。
    s = once(s, '    if (!g_seen.insert(prog).second) return;', '''
    if (xc::ps5::first_use && !xc::ps5::preview_parts(xc::ps5::in_event.load(std::memory_order_relaxed),
            g_seen.size(),g_hot.size(),g_libs.size(),g_hot_q.size()+g_cold_q.size()+g_exact_q.size(),g_rasters.size()))
        return;
    if (!g_seen.insert(prog).second) return;''')
    anchor = '    ++g_stats.prog_bound;'
    s = once(s, anchor, anchor + '''
    if (xc::ps5::first_use) {
        if (g_stop || g_covered.count(prog) || g_hot.count(prog)) return;
        if (g_seen.count(prog)) {
            g_hot.insert(prog);
            ++g_stats.prog_bound_new;
            xc::ps5::promote(g_cold_q,g_hot_q,prog);
            g_cv.notify_all();
            return;
        }
        const auto queued=g_hot_q.size()+g_cold_q.size()+g_exact_q.size();
        if (!xc::ps5::schedule_parts(g_libs.size(),queued,g_rasters.size())) return;
    }''')
    s = once(s, '    if (async && pending && frames_flowing()) {',
             '    if (!xc::ps5::first_use && async && pending && frames_flowing()) {')
    # 使用绘制时的实际变体和布局。已有部件沿用原有 get_part 的单次构建机制，
    # 避免工作线程在生成部件时渲染线程又串行编译相同的整条管线。
    s = once(s, '    t_link_key = &key;', '''    if (xc::ps5::first_use) {
        const auto pk=pre_key(sm,layout,r), fk=fs_key(sm,layout);
        std::lock_guard<std::mutex> lk(g_mu);
        const auto missing=4-g_libs.count(pk)-g_libs.count(fk)-g_libs.count(vi_key(key))-g_libs.count(fo_key(key));
        if (g_stop ||
            (part_done_locked(pk) && !g_libs.at(pk).pipe) ||
            (part_done_locked(fk) && !g_libs.at(fk).pipe)) return VK_NULL_HANDLE;
        // 缺两块时，工作线程优先编译确定的片元部件，渲染线程可同时处理顶点部件。
        // get_part 在同一把锁下认领；任务尚未开始时绘制方也能先拿到，不等普通队列。
        if (xc::ps5::link_room(g_libs.size(),missing) && !g_libs.count(pk) && !g_libs.count(fk) && !g_workers.empty() &&
            g_hot_q.size()+g_cold_q.size()+g_exact_q.size()<64) {
            const auto shader=sm.m[1];
            const auto* pl=&layout;
            queue_exact_locked(fk,[shader,pl]{ return build_fs(shader,*pl); });
        }
    }
    auto drop=[](VkPipeline p){vkDestroyPipeline(vkdev(),p,nullptr);};
    xc::ps5::LinkParts<VkPipeline,decltype(drop)> transient(drop);
    t_link_key = &key;''')
    for i in range(4):
        begin = s.index(f'    parts[{i}] = get_part(')
        line = s[begin:s.index('\n',begin)]
        if not line.endswith('});'):
            raise ValueError("管线部件链接入口已变更")
        s = once(s,line,line[:-2]+f', &transient.owned[{i}]);')
    return s


def key_writer(s, once):
    s = '#include "first_use.hpp"\n' + s
    # 上游返回的是被提到队首的任务数。已完成的预热任务也能覆盖程序，
    # 且仅共享一个阶段的记录不能代表这个程序。
    s = once(s, '    gpl_program(stages, prewarm_program(stages) != 0);', '''
    bool covered=prewarm_program(stages)!=0;
    if (xc::ps5::first_use && stages && stages[0] && stages[1]) {
        const uint64_t program[]={parse_hash(stages[0]->hash),parse_hash(stages[1]->hash),
                                  stages[2]?parse_hash(stages[2]->hash):0};
        std::lock_guard<std::mutex> lk(g_mu);
        const auto range=g_by_any.equal_range(program[0]);
        covered=false;
        for (auto it=range.first;it!=range.second;++it) {
            if (xc::ps5::same_program(g_recs[it->second].h,program)) { covered=true; break; }
        }
    }
    gpl_program(stages,covered);''')
    # 新键已在 g_recs，保存线程只在持锁时拷贝一小批。正常退出时排空。
    s = once(s, 'void append_record(const Rec& r) {', 'bool append_records(const Rec* records,size_t count) {')
    s = once(s, '''    if (!f) return;
    if (fresh) {''', '''    if (!f) return false;
    if (fresh) {''')
    s = once(s, '    f.write(reinterpret_cast<const char*>(&r), sizeof r);', '''
    f.write(reinterpret_cast<const char*>(records),sizeof(Rec)*count);
    f.close();
    return bool(f);''')
    s = once(s, '    append_record(r);', '    g_cv.notify_all();  // 只唤醒，绘制线程不做磁盘操作。')
    s = once(s, '''    while (!g_stop) {
        g_cv.wait_for(lk, std::chrono::seconds(2), [] { return g_stop; });
        if (g_stop) break;''', '''
    size_t saved=g_stats.loaded;
    bool writable=true;
    Rec batch[xc::ps5::key_batch];
    auto next_report=std::chrono::steady_clock::now()+std::chrono::seconds(2);
    for (;;) {
        g_cv.wait_for(lk,std::chrono::milliseconds(250),[&]{ return g_stop || (writable && saved<g_recs.size()); });
        if (!g_stop && writable && saved<g_recs.size() && g_recs.size()-saved<xc::ps5::key_batch)
            g_cv.wait_for(lk,std::chrono::milliseconds(12),[]{ return g_stop; });
        while (writable && saved<g_recs.size()) {
            const size_t count=std::min(xc::ps5::key_batch,g_recs.size()-saved);
            std::memcpy(batch,g_recs.data()+saved,sizeof(Rec)*count);
            lk.unlock();
            writable=append_records(batch,count);
            if (!writable) NXLOG_W(kTag,"key append failed, pausing writes until restart");
            lk.lock();
            if (writable) saved+=count;
        }
        if (!g_stop && std::chrono::steady_clock::now()<next_report) continue;
        if(xc_coverage.size) {
            auto batch_stats=xc_coverage;
            xc_coverage.size=0;
            lk.unlock();
            batch_stats.drain([](auto c){
                NXLOG_I(kTag,"coverage scene=%llu kind=%u first=%u exact=%u ready=%u predicted=%u new=%u",
                    (unsigned long long)c.scene,c.kind,c.total(),c.exact,c.ready,c.predicted,c.missing);
            });
            lk.lock();
        }
        if (g_stop) break;
        next_report=std::chrono::steady_clock::now()+std::chrono::seconds(2);''')
    return s


def prewarm(s, once):
    s = '#include "pipeline.hpp"\n#include "pipeline_seed.hpp"\n#include "native_session.hpp"\n' + s
    s = '#include "pipeline_coverage.hpp"\n#include "pipeline_resume.hpp"\n#include "pipeline_boot.hpp"\n#include "pipeline_predict.hpp"\n#include "full_prepare.hpp"\n' + s + '''
namespace nxrt::nvn::be::gpu {
#include "pipeline_forecast.inc"
}
namespace nxrt::nvn::be::gpu { bool xc_cold_cache(); }
namespace xc::ps5::prime {
bool begin() {
    using namespace nxrt::nvn::be::gpu;
    if(!nxrt::config_get_bool("nvn","prewarm",true) ||
       !nxrt::config_get_bool("nvn","prewarm_boot",true) ||
       nxrt::config_get_str("nvn","pipeline_keys","pipeline_keys.bin").empty()) return false;
    const bool cold=xc_forecast_cold || xc_cold_cache();
    prewarm_init();
    const auto p=progress();
    NXLOG_I("package","pipeline boot cold=%d jobs=%u",int(cold),p.total);
    return cold && p.total;
}
Progress progress() {
    const auto s=nxrt::nvn::be::gpu::prewarm_stats();
    return {unsigned(s.queued),unsigned(s.built),unsigned(s.failed)};
}
void persist() {
    nxrt::nvn::be::gpu::pipeline_cache_save();
    NXLOG_I("package","pipeline boot snapshot ready=%d",int(snapshot_ready.load()));
}
}
'''
    s = once(s, 'PrewarmStats g_stats;', '''PrewarmStats g_stats;
xc::ps5::Coverage xc_coverage;
std::unordered_set<uint64_t> xc_forecast_keys;
void xc_sample(bool known,bool ready,bool predicted) {
    xc_coverage.note(xc::ps5::coverage_scene.load(std::memory_order_relaxed),
        xc::ps5::in_event.load()?2:xc::ps5::game_paused.load()?1:0,known,ready,predicted);
}''')
    s = once(s, '    if (!j) return false;\n    bool asked = false;', '''    if (!j) return false;
    xc_sample(true,j->state==2 && j->pipe,false);
    bool asked = false;''')
    s = once(s, '    ++g_stats.recorded;', '''    xc_sample(false,false,xc_forecast_keys.count(digest_of(r))!=0);
    ++g_stats.recorded;''')
    # 只有通过原包校验且使用对应着色器目录的正式入口才接入清单。
    anchor = '        const bool boot = config_get_bool("nvn", "prewarm_boot", true);'
    s = once(s, anchor, anchor + '''
        if (auto* session=xc::boot::local_session; boot && session && session->valid() &&
            !session->shaderDirectory->empty() && g_path==*session->shaderDirectory+"/pipeline_keys.bin.xc2-v1") {
            using xc::ps5::seed::State;
            static_assert(kRestBytes==sizeof(State) && sizeof(Rec)==312);
            static_assert(offsetof(GraphicsKey,attr)==kStageBytes+offsetof(State,attr) &&
                offsetof(GraphicsKey,binding_instance)==kStageBytes+offsetof(State,instance) &&
                offsetof(GraphicsKey,blend_enable)==kStageBytes+offsetof(State,blend) &&
                offsetof(GraphicsKey,logic_op_enable)==kStageBytes+offsetof(State,raster) &&
                offsetof(GraphicsKey,sdr_tone_map)==kStageBytes+offsetof(State,raster)+12);
            const auto local=g_recs.size();
            const auto added=xc::ps5::seed::merge<Rec>(g_recs,g_digests,g_by_any,digest_of);
            g_stats.loaded=g_recs.size();
            NXLOG_I(kTag,"pipeline recipes local=%zu included=%zu added=%zu total=%zu",
                local,std::size(xc::ps5::seed::recipes),added,g_recs.size());
        }''')
    s = once(s, '    uint64_t logged = 0;', '''    uint64_t logged = 0;
    xc::ps5::SnapshotSchedule snapshots;''')
    s = once(s, '            next_cache_save = now_tp + std::chrono::seconds(30);', '''
            next_cache_save = now_tp + std::chrono::seconds(30);
            if (!snapshots.due(xc::ps5::snapshot_ready.load(),xc::ps5::game_paused.load(),g_stats.recorded)) {
                if (snapshots.skipped==1) NXLOG_I(kTag,"snapshot postponed recorded=%llu",
                    static_cast<unsigned long long>(g_stats.recorded));
                continue;
            }''')
    s = once(s, '            pipeline_cache_save();', '''
            auto t0=std::chrono::steady_clock::now();
            pipeline_cache_save();
            NXLOG_I(kTag,"snapshot elapsed_ms=%.2f",std::chrono::duration<double,std::milli>(
                std::chrono::steady_clock::now()-t0).count());''')
    s = once(s, '        load_file();', '''        g_path += ".xc2-v1";
        load_file();''')
    s = once(s, 'std::clamp<int64_t>(hw / 6, 1, 4)',
             'std::clamp<int64_t>(hw / 4, 1, !boot || g_recs.size()<256 ? 1 : g_recs.size()<4096 ? 2 : 4)')
    s = once(s, '        for (int64_t i = 0; i < want; ++i)',
             '        for (int64_t i = 0; i < std::clamp<int64_t>(want,1,4); ++i)')
    # 中断写入会留下半条记录，先截掉不完整的末尾，后续追加才能保持对齐。
    return once(s, '    g_stats.loaded = g_recs.size();', '''    if (f.eof() && f.gcount()>0 && !f.bad()) {
        auto tail=f.gcount();
        f.close();
        std::error_code ec;
        auto length=std::filesystem::file_size(g_path,ec);
        if (!ec && length>=16 && (length-16)%sizeof(Rec)==size_t(tail))
            std::filesystem::resize_file(g_path,length-tail,ec);
    }
    g_stats.loaded = g_recs.size();''')
