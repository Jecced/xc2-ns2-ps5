// SPDX-License-Identifier: GPL-3.0-or-later
// 在 NVN 回放的匿名命名空间内引入。每个逻辑查询沿用原槽记录第一段，
// 其余段各用专用槽。只有报告结果时才发出查询拷贝和加法指令。
static constexpr uint32_t xc_query_sum[] =
#include "query_sum.inc"
;

struct XcQueries {
    static constexpr unsigned limit=xc::flow::fixedLimit;
    static_assert(limit==16);
    static constexpr unsigned result=(limit+1)*16, bytes=result+16;
    struct Chain {
        VkQueryPool pool{};
        unsigned count{};
    } chain[3]{};
    VkDescriptorPool descriptors{};
    VkDescriptorSetLayout layout{};
    VkDescriptorSet set{};
    VkPipelineLayout pipelineLayout{};
    VkPipeline pipeline{};
    gfx::Buffer scratch{};
    bool failed{};

    static int active(unsigned k) { return k ? g_cw[k-1].active : g_occ_active; }
    static VkQueryPool original(unsigned k) { return k ? g_cw[k-1].pool : g_occ_pool; }
    static bool checking() {
#ifdef XC_DEVTOOLS
        static const bool verify=nxrt::config_get_bool("nvn","xc_query_check",false);
        return verify;
#else
        return false;
#endif
    }
    void destroy() {
        const auto d=vkdev();
        for(auto& c:chain) if(c.pool) vkDestroyQueryPool(d,c.pool,nullptr);
        if(pipeline) vkDestroyPipeline(d,pipeline,nullptr);
        if(pipelineLayout) vkDestroyPipelineLayout(d,pipelineLayout,nullptr);
        if(descriptors) vkDestroyDescriptorPool(d,descriptors,nullptr);
        if(layout) vkDestroyDescriptorSetLayout(d,layout,nullptr);
        if(scratch) device().destroy_buffer(scratch);
        *this={};
    }
    bool init() {
        const auto d=vkdev();
        if(device().create_buffer(bytes,VK_BUFFER_USAGE_TRANSFER_SRC_BIT|VK_BUFFER_USAGE_TRANSFER_DST_BIT|
            VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,gfx::MemoryUse::GpuOnly,&scratch,"xc query parts")!=VK_SUCCESS) return false;
        VkDescriptorSetLayoutBinding binding{0,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,1,VK_SHADER_STAGE_COMPUTE_BIT,nullptr};
        VkDescriptorSetLayoutCreateInfo li{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        li.bindingCount=1; li.pBindings=&binding;
        if(vkCreateDescriptorSetLayout(d,&li,nullptr,&layout)!=VK_SUCCESS) return false;
        VkDescriptorPoolSize size{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,1};
        VkDescriptorPoolCreateInfo pi{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        pi.maxSets=pi.poolSizeCount=1; pi.pPoolSizes=&size;
        if(vkCreateDescriptorPool(d,&pi,nullptr,&descriptors)!=VK_SUCCESS) return false;
        VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        ai.descriptorPool=descriptors; ai.descriptorSetCount=1; ai.pSetLayouts=&layout;
        if(vkAllocateDescriptorSets(d,&ai,&set)!=VK_SUCCESS) return false;
        VkDescriptorBufferInfo buf{scratch.buffer,0,bytes};
        VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        w.dstSet=set; w.descriptorCount=1; w.descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_BUFFER; w.pBufferInfo=&buf;
        vkUpdateDescriptorSets(d,1,&w,0,nullptr);
        VkPipelineLayoutCreateInfo lc{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        lc.setLayoutCount=1; lc.pSetLayouts=&layout;
        if(vkCreatePipelineLayout(d,&lc,nullptr,&pipelineLayout)!=VK_SUCCESS) return false;
        VkShaderModuleCreateInfo mi{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        mi.codeSize=sizeof(xc_query_sum); mi.pCode=xc_query_sum;
        VkShaderModule module{};
        if(vkCreateShaderModule(d,&mi,nullptr,&module)!=VK_SUCCESS) return false;
        VkComputePipelineCreateInfo ci{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
        ci.layout=pipelineLayout;
        ci.stage.sType=VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        ci.stage.stage=VK_SHADER_STAGE_COMPUTE_BIT;
        ci.stage.module=module; ci.stage.pName="main";
        const auto rc=create_compute_pipeline_tracked(d,pipeline_cache_handle(),&ci,&pipeline);
        vkDestroyShaderModule(d,module,nullptr);
        return rc==VK_SUCCESS;
    }
    bool ready() {
        static const bool on=nxrt::config_get_bool("nvn","xc_query_parts",true);
        if(!on || failed || mirror_capture_on() || P.open) return false;
        if(!pipeline && !init()) {
            failed=true;
            NXLOG_W("xc2.query","merge pipeline unavailable, retaining query boundaries");
            return false;
        }
        for(unsigned k=0;k<3;++k) if(active(k)>=0) {
            auto& c=chain[k];
            if(c.count>=limit) return false;
            if(c.pool) continue;
            VkQueryPoolCreateInfo info{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
            info.queryCount=limit;
            info.queryType=k==0 ? VK_QUERY_TYPE_OCCLUSION : k==1 ? VK_QUERY_TYPE_PIPELINE_STATISTICS :
                VK_QUERY_TYPE_TRANSFORM_FEEDBACK_STREAM_EXT;
            if(k==1) info.pipelineStatistics=VK_QUERY_PIPELINE_STATISTIC_INPUT_ASSEMBLY_PRIMITIVES_BIT;
            if(vkCreateQueryPool(vkdev(),&info,nullptr,&c.pool)!=VK_SUCCESS) {
                failed=true;
                NXLOG_W("xc2.query","continuation pool unavailable kind=%u",k);
                return false;
            }
            NXLOG_I("xc2.query","continuation kind=%u precise=%u check=%u",k,
                unsigned(device().features().occlusion_query_precise),unsigned(checking()));
        }
        return true;
    }
    void end(VkCommandBuffer cb,unsigned k) const {
        const auto& c=chain[k];
        const auto pool=c.count ? c.pool : original(k);
        const auto i=c.count ? c.count-1 : unsigned(active(k));
        if(k==2) vkCmdEndQueryIndexedEXT(cb,pool,i,0);
        else vkCmdEndQuery(cb,pool,i);
    }
    void pause(VkCommandBuffer cb) const {
        for(unsigned k=0;k<3;++k) if(active(k)>=0) end(cb,k);
    }
    void resume(VkCommandBuffer cb) {
        for(unsigned k=0;k<3;++k) if(active(k)>=0) {
            auto& c=chain[k];
            const auto i=c.count++;
            vkCmdResetQueryPool(cb,c.pool,i,1);
            const auto flags=k==0 && device().features().occlusion_query_precise ? VK_QUERY_CONTROL_PRECISE_BIT : 0;
            if(k==2) vkCmdBeginQueryIndexedEXT(cb,c.pool,i,0,0);
            else vkCmdBeginQuery(cb,c.pool,i,flags);
            ++xc::flow::current->continued[k];
        }
    }

    // 一条有序图形队列共用一个暂存区。复用前后均有屏障，提交线程不读回也不等待。
    void sum(unsigned k,unsigned first,uint64_t timestamp,bool dropped) {
        auto cb=F->cb;
        const auto& c=chain[k];
        constexpr auto flags=VK_QUERY_RESULT_64_BIT|VK_QUERY_RESULT_WAIT_BIT;
        auto b=scratch.buffer;
        memory_barrier(cb);
        vkCmdCopyQueryPoolResults(cb,original(k),first,1,b,0,16,flags);
        vkCmdCopyQueryPoolResults(cb,c.pool,0,c.count,b,16,16,flags);
        vkCmdUpdateBuffer(cb,b,result+8,8,&timestamp);
        memory_barrier(cb);
        vkCmdBindPipeline(cb,VK_PIPELINE_BIND_POINT_COMPUTE,pipeline);
        vkCmdBindDescriptorSets(cb,VK_PIPELINE_BIND_POINT_COMPUTE,pipelineLayout,0,1,&set,0,nullptr);
        vkCmdDispatch(cb,c.count+1,1,1);
        memory_barrier(cb);
#ifdef XC_DEVTOOLS
        if(checking()) verify(k,c.count+1,timestamp,dropped);
#endif
    }
#ifdef XC_DEVTOOLS
    void verify(unsigned k,unsigned n,uint64_t timestamp,bool dropped) {
        static uint64_t seen[3][2]{};
        const auto seq=++seen[k][unsigned(dropped)];
        if(seq>32 && seq%60) return;
        gfx::Buffer rb{};
        if(device().create_buffer(bytes,VK_BUFFER_USAGE_TRANSFER_DST_BIT,gfx::MemoryUse::Readback,
            &rb,"xc query check")!=VK_SUCCESS) { NXLOG_W("xc2.qcheck","readback failed"); return; }
        VkBufferCopy copy{0,0,bytes};
        vkCmdCopyBuffer(F->cb,scratch.buffer,rb.buffer,1,&copy);
        F->defer([rb,k,n,timestamp,dropped,seq]() mutable {
            device().invalidate_buffer(rb);
            if(rb.mapped) {
                uint64_t v[bytes/8];
                std::memcpy(v,rb.mapped,bytes);
                uint64_t total=0;
                unsigned nonzero=0;
                for(unsigned i=0;i<n;++i) { total+=v[2*i]; nonzero+=v[2*i]!=0; }
                const bool ok=total==v[result/8] && v[result/8+1]==timestamp;
                NXLOG_I("xc2.qcheck","kind=%u dropped=%u seq=%llu parts=%u nonzero=%u cpu=%llu gpu=%llu ok=%u",
                    k,unsigned(dropped),(unsigned long long)seq,n,nonzero,(unsigned long long)total,
                    (unsigned long long)v[result/8],unsigned(ok));
            } else NXLOG_W("xc2.qcheck","not mapped");
            device().destroy_buffer(rb);
        });
    }
#endif
    void discard(unsigned k) {
        if(!chain[k].count) return;
        if(checking()) sum(k,unsigned(active(k)),F->serial,true);
        ++xc::flow::current->discarded[k];
        chain[k].count=0;
    }
    void clear() { for(auto& c:chain) c.count=0; }
};
XcQueries xc_queries;
