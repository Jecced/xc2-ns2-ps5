"""把 PS5 版本化缓存接到 NVN 的实际加载、保存和预热路径。"""


def pipeline(s, once, section):
    s = '#include "pipeline.hpp"\n' + s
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
""")
    s = once(s, """        vkCreatePipelineCache(vkdev(), &ci, nullptr, &g_cache);
    } else if (!data.empty()) {""", """        g_cache=VK_NULL_HANDLE;
        if (vkCreatePipelineCache(vkdev(), &ci, nullptr, &g_cache)!=VK_SUCCESS) {
            g_cache=VK_NULL_HANDLE;
            xc::ps5::cache_status="驱动不可用";
        } else xc::ps5::cache_status="驱动拒绝，重建";
        g_cache_big.store(false);
    } else if (!data.empty()) {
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
        g_new_since_save.fetch_add(3000);
        g_cache_dirty.store(true);
        xc::ps5::cache_status="写入失败";
        return;
    }
    g_cache_big.store(n>=(64u<<20));
    xc::ps5::cache_status="已保存";""")


def prewarm(s, once):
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
