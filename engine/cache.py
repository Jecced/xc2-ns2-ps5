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
    s = '#include <nmmintrin.h>\n#include "pipeline.hpp"\n' + s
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
    g_cache_big.store(n>=(64u<<20));
    xc::ps5::snapshot_ready=true;
    xc::ps5::cache_status="已保存";""")


def prewarm(s, once):
    s = '#include "pipeline.hpp"\n' + s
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
