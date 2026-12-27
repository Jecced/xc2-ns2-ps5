// SPDX-License-Identifier: GPL-3.0-or-later
// 仅在后端已就绪、整管线预热和游戏线程尚未开始时调用。
static bool xc_parts_ready=false;
bool xc_forecast_enabled() {
    return xc_parts_ready && g_cache && !g_cache_path.empty() && g_cache_save_on.load();
}
static xc::ps5::PipelineKey xc_parts_key;
int xc_start_parts(const std::string& path,uint64_t schema,bool compact,uint64_t previous,xc::ps5::resume::Parts* cursor) {
    ensure_cache();
    std::lock_guard<std::mutex> lk(g_cache_mu);
    if(!schema || !g_cache || !g_cache_save_on.load() || g_cache_path.empty() ||
       g_gpl_cache_tried || !g_layouts.empty() || !g_modules.empty()) return -1;
    xc_parts_key=xc_key;
    xc_parts_key.schema=schema;
    const auto status=xc::ps5::cache_status.load();
    std::unique_ptr<uint8_t[]> bytes;
    bool supplement=false;
    auto data=xc_parts_key.restore_parts(path.c_str(),bytes,previous,supplement);
    xc::ps5::resume::Parts resume{};
    if(data.empty() && cursor && !compact) {
        struct stat st{};
        if(!stat(path.c_str(),&st) && S_ISREG(st.st_mode) &&
           st.st_size>int64_t(xc::cache_header_size+sizeof resume+sizeof(xc::ps5::PipelineHeader)) &&
           st.st_size<=int64_t(xc::cache_header_size+sizeof resume+xc::ps5::cache_limit)) {
            const size_t n=size_t(st.st_size)-xc::cache_header_size;
            bytes.reset(new(std::nothrow) uint8_t[n]);
            if(bytes && xc::load_cache(path.c_str(),xc::ps5::resume::partial(xc_parts_key.id()),{bytes.get(),n})) {
                std::memcpy(&resume,bytes.get(),sizeof resume);
                std::span<uint8_t> body(bytes.get()+sizeof resume,n-sizeof resume);
                if(resume.valid() && xc_parts_key.matches(body)) data=body;
            }
        }
    }
    xc::ps5::cache_status=status;
    VkPipelineCacheCreateInfo ci{VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO};
    VkPipelineCache cache=VK_NULL_HANDLE;
    if(data.size()>sizeof(xc::ps5::PipelineHeader)) {
        ci.initialDataSize=data.size();
        ci.pInitialData=data.data();
        if(vkCreatePipelineCache(vkdev(),&ci,nullptr,&cache)==VK_SUCCESS) {
            // Vulkan 可以忽略不兼容的初始数据。拒绝只有文件头的空缓存。
            size_t restored=0;
            if(vkGetPipelineCacheData(vkdev(),cache,&restored,nullptr)==VK_SUCCESS &&
               restored>sizeof(xc::ps5::PipelineHeader)) {
                xc_parts_ready=true;
                if(cursor && resume.valid()) *cursor=resume;
                NXLOG_I("package","shader parts %s=1 bytes=%zu restored=%zu",compact?"reload":resume.done?"resume":supplement?"upgrade":"reuse",data.size(),restored);
            } else vkDestroyPipelineCache(vkdev(),cache,nullptr);
        }
    }
    if(!xc_parts_ready) {
        bytes.reset();
        ci.initialDataSize=0;
        ci.pInitialData=nullptr;
        if(vkCreatePipelineCache(vkdev(),&ci,nullptr,&cache)!=VK_SUCCESS) return -1;
    }
    g_gpl_cache=cache;
    g_gpl_cache_tried=true;
    g_gpl_cache_ready.store(true,std::memory_order_release);
    return xc_parts_ready?(resume.done?3:supplement?2:1):0;
}
void xc_release_parts() {
    // 整管线预热尚未开始。驱动缓存中长寿命的二进制对象会把编译期的堆段钉住，
    // 先释放本轮对象，再由 SDK 收缩空闲段，随后与热启动共用同一个恢复入口。
    std::lock_guard<std::mutex> lk(g_cache_mu);
    std::unique_lock<std::shared_mutex> rw(g_cache_rw_mu);
    g_gpl_cache_ready.store(false,std::memory_order_release);
    if(g_gpl_cache) vkDestroyPipelineCache(vkdev(),g_gpl_cache,nullptr);
    g_gpl_cache=VK_NULL_HANDLE;
    g_gpl_cache_tried=false;
    xc_parts_ready=false;
}
bool xc_save_parts(const std::string& path,xc::ps5::resume::Parts cursor) {
    const size_t prefix=cursor.done?sizeof cursor:0;
    if(prefix && !cursor.valid()) return false;
    size_t n=0;
    std::unique_ptr<uint8_t[]> bytes;
    {
        std::unique_lock<std::shared_mutex> lk(g_cache_rw_mu);
        if(!g_gpl_cache || vkGetPipelineCacheData(vkdev(),g_gpl_cache,&n,nullptr)!=VK_SUCCESS ||
           n<=sizeof(xc::ps5::PipelineHeader) || n>xc::ps5::cache_limit) return false;
        bytes.reset(new(std::nothrow) uint8_t[n+prefix]);
        if(!bytes) return false;
        const auto capacity=n;
        if(vkGetPipelineCacheData(vkdev(),g_gpl_cache,&n,bytes.get()+prefix)!=VK_SUCCESS || capacity!=n) return false;
    }
    if(prefix) {
        if(!xc_parts_key.matches({bytes.get()+prefix,n})) return false;
        std::memcpy(bytes.get(),&cursor,prefix);
        return xc::save_cache(path.c_str(),xc::ps5::resume::partial(xc_parts_key.id()),
                              {bytes.get(),prefix+n})!=xc::WriteResult::failed;
    }
    bool ok=xc_parts_key.persist(path.c_str(),{bytes.get(),n})!=xc::WriteResult::failed;
    NXLOG_I("package","shader parts saved=%d bytes=%zu",int(ok),n);
    return ok;
}
