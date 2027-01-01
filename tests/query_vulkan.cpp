// SPDX-License-Identifier: GPL-3.0-or-later
// 无窗口 Vulkan 测试。使用和主机相同的计数链、查询拷贝、合并着色器和偏移。
#include <vulkan/vulkan.h>
#include "../engine/overlap.hpp"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <vector>

#define OK(call) assert((call)==VK_SUCCESS)
#define NXLOG_W(tag, ...) std::printf(__VA_ARGS__)
#define NXLOG_I(tag, ...) std::printf(__VA_ARGS__)

namespace {
VkDevice d{};
VkPhysicalDevice phys{};
VkQueue queue{};
VkQueryPool g_occ_pool{};
int g_occ_active=-1;
struct Counter { VkQueryPool pool{}; int active=-1; } g_cw[2];
struct Pass { bool open{}; } P;
struct Frame { VkCommandBuffer cb{}; uint64_t serial=1; } frame,*F=&frame;
namespace nxrt { bool config_get_bool(const char*,const char*,bool enabled) { return enabled; } }
bool mirror_capture_on() { return false; }
VkDevice vkdev() { return d; }
VkPipelineCache pipeline_cache_handle(){ return VK_NULL_HANDLE; }
VkResult create_compute_pipeline_tracked(VkDevice dev,VkPipelineCache cache,
    VkComputePipelineCreateInfo* ci,VkPipeline* out) {
    return vkCreateComputePipelines(dev,cache,1,ci,nullptr,out);
}
void memory_barrier(VkCommandBuffer cb) {
    VkMemoryBarrier b{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
    b.srcAccessMask=VK_ACCESS_MEMORY_WRITE_BIT;
    b.dstAccessMask=VK_ACCESS_MEMORY_READ_BIT|VK_ACCESS_MEMORY_WRITE_BIT;
    vkCmdPipelineBarrier(cb,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
        0,1,&b,0,nullptr,0,nullptr);
}
namespace gfx {
enum class MemoryUse { GpuOnly };
struct Buffer {
    VkBuffer buffer{};
    VkDeviceMemory memory{};
    explicit operator bool() const { return buffer!=VK_NULL_HANDLE; }
};
}
struct Host {
    bool occlusion_query_precise=true;
    Host& features() {return *this;}
    VkResult create_buffer(VkDeviceSize size,VkBufferUsageFlags usage,gfx::MemoryUse,gfx::Buffer* out,const char*) {
        VkBufferCreateInfo bc{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        bc.size=size; bc.usage=usage;
        OK(vkCreateBuffer(d,&bc,nullptr,&out->buffer));
        VkMemoryRequirements req{};
        vkGetBufferMemoryRequirements(d,out->buffer,&req);
        VkPhysicalDeviceMemoryProperties mem{};
        vkGetPhysicalDeviceMemoryProperties(phys,&mem);
        uint32_t i=0;
        const auto both=VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
        while(i<mem.memoryTypeCount && (!(req.memoryTypeBits&(1u<<i)) ||
            (mem.memoryTypes[i].propertyFlags&both)!=both)) ++i;
        assert(i<mem.memoryTypeCount);
        VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,nullptr,req.size,i};
        OK(vkAllocateMemory(d,&ai,nullptr,&out->memory));
        return vkBindBufferMemory(d,out->buffer,out->memory,0);
    }
    void destroy_buffer(gfx::Buffer& b) {
        vkDestroyBuffer(d,b.buffer,nullptr);
        vkFreeMemory(d,b.memory,nullptr);
    }
} host;
Host& device() {return host;}
#include "../engine/query_parts.inc"

static constexpr uint32_t vertex[] =
#include "query_test.vert.inc"
;
static constexpr uint32_t fragment[] =
#include "query_test.frag.inc"
;
VkPipelineLayout layout{};
VkRenderPass pass{};
VkFramebuffer fb{};
VkPipeline graphicsPipe{};
VkCommandPool pool{};
VkImage target{};
VkDeviceMemory targetMemory{};
VkImageView view{};
constexpr VkImageSubresourceRange color{VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1};
void make_pass() {
    // 每次绘制加一。跨段仍然使用同一布局，缺失 LOAD 或 STORE 会破坏累计值。
    constexpr auto format=VK_FORMAT_R32_SFLOAT;
    VkFormatProperties properties{};
    vkGetPhysicalDeviceFormatProperties(phys,format,&properties);
    assert(properties.optimalTilingFeatures & VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BLEND_BIT);
    VkImageCreateInfo image{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    image.imageType=VK_IMAGE_TYPE_2D; image.format=format; image.extent={8,8,1};
    image.mipLevels=image.arrayLayers=1; image.samples=VK_SAMPLE_COUNT_1_BIT;
    image.usage=VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT|VK_IMAGE_USAGE_TRANSFER_SRC_BIT|VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    OK(vkCreateImage(d,&image,nullptr,&target));
    VkMemoryRequirements req{};
    vkGetImageMemoryRequirements(d,target,&req);
    assert(req.memoryTypeBits);
    VkMemoryAllocateInfo alloc{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    alloc.allocationSize=req.size;
    while (!(req.memoryTypeBits & (1u<<alloc.memoryTypeIndex))) ++alloc.memoryTypeIndex;
    OK(vkAllocateMemory(d,&alloc,nullptr,&targetMemory));
    OK(vkBindImageMemory(d,target,targetMemory,0));
    VkImageViewCreateInfo viTarget{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    viTarget.image=target; viTarget.viewType=VK_IMAGE_VIEW_TYPE_2D; viTarget.format=format;
    viTarget.subresourceRange=color;
    OK(vkCreateImageView(d,&viTarget,nullptr,&view));
    VkAttachmentDescription attachment{};
    attachment.format=format; attachment.samples=VK_SAMPLE_COUNT_1_BIT;
    attachment.loadOp=VK_ATTACHMENT_LOAD_OP_LOAD; attachment.storeOp=VK_ATTACHMENT_STORE_OP_STORE;
    attachment.initialLayout=attachment.finalLayout=VK_IMAGE_LAYOUT_GENERAL;
    VkAttachmentReference ref{0,VK_IMAGE_LAYOUT_GENERAL};
    VkSubpassDescription sub{};
    sub.colorAttachmentCount=1; sub.pColorAttachments=&ref;
    sub.pipelineBindPoint=VK_PIPELINE_BIND_POINT_GRAPHICS;
    VkRenderPassCreateInfo rc{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
    rc.attachmentCount=1; rc.pAttachments=&attachment;
    rc.subpassCount=1; rc.pSubpasses=&sub;
    OK(vkCreateRenderPass(d,&rc,nullptr,&pass));
    VkFramebufferCreateInfo fc{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
    fc.attachmentCount=1; fc.pAttachments=&view;
    fc.renderPass=pass; fc.width=fc.height=8; fc.layers=1;
    OK(vkCreateFramebuffer(d,&fc,nullptr,&fb));
    VkPipelineLayoutCreateInfo lc{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    OK(vkCreatePipelineLayout(d,&lc,nullptr,&layout));
    VkPipelineShaderStageCreateInfo stages[2]{};
    for(int i=0;i<2;++i){
        VkShaderModuleCreateInfo mi{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        mi.pCode=i?fragment:vertex;
        mi.codeSize=i?sizeof(fragment):sizeof(vertex);
        auto& st=stages[i];
        st.sType=VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        st.stage=i?VK_SHADER_STAGE_FRAGMENT_BIT:VK_SHADER_STAGE_VERTEX_BIT;
        st.pName="main";
        OK(vkCreateShaderModule(d,&mi,nullptr,&st.module));
    }
    VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
    ia.topology=VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    VkViewport vp{0,0,8,8,0,1};
    VkRect2D rect{{0,0},{8,8}};
    VkPipelineViewportStateCreateInfo vs{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
    vs.viewportCount=vs.scissorCount=1; vs.pViewports=&vp; vs.pScissors=&rect;
    VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
    rs.lineWidth=1;
    VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
    ms.rasterizationSamples=VK_SAMPLE_COUNT_1_BIT;
    VkPipelineColorBlendStateCreateInfo blend{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
    VkPipelineColorBlendAttachmentState add{};
    add.colorWriteMask=VK_COLOR_COMPONENT_R_BIT; add.blendEnable=VK_TRUE;
    add.srcColorBlendFactor=add.dstColorBlendFactor=VK_BLEND_FACTOR_ONE;
    blend.attachmentCount=1; blend.pAttachments=&add;
    VkGraphicsPipelineCreateInfo gc{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
    gc.layout=layout; gc.renderPass=pass; gc.stageCount=2; gc.pStages=stages;
    gc.pVertexInputState=&vi; gc.pInputAssemblyState=&ia; gc.pViewportState=&vs;
    gc.pMultisampleState=&ms; gc.pRasterizationState=&rs; gc.pColorBlendState=&blend;
    OK(vkCreateGraphicsPipelines(d,VK_NULL_HANDLE,1,&gc,nullptr,&graphicsPipe));
    for(auto& s:stages) vkDestroyShaderModule(d,s.module,nullptr);
}
void begin() {
    VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    ai.commandPool=pool; ai.commandBufferCount=1;
    OK(vkAllocateCommandBuffers(d,&ai,&F->cb));
    VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    OK(vkBeginCommandBuffer(F->cb,&bi));
}
void send() {
    OK(vkEndCommandBuffer(F->cb));
    VkSubmitInfo s{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    s.commandBufferCount=1; s.pCommandBuffers=&F->cb;
    OK(vkQueueSubmit(queue,1,&s,VK_NULL_HANDLE));
}
uint64_t measure(unsigned parts,unsigned draws,bool tracked=false) {
    xc_queries.clear();
    begin();
    VkImageMemoryBarrier init{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
    init.image=target; init.subresourceRange=color;
    init.srcQueueFamilyIndex=init.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;
    init.newLayout=VK_IMAGE_LAYOUT_GENERAL; init.dstAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;
    vkCmdPipelineBarrier(F->cb,VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,
        0,0,nullptr,0,nullptr,1,&init);
    VkClearColorValue zero{};
    vkCmdClearColorImage(F->cb,target,VK_IMAGE_LAYOUT_GENERAL,&zero,1,&color);
    memory_barrier(F->cb);
    vkCmdResetQueryPool(F->cb,g_occ_pool,0,1);
    vkCmdBeginQuery(F->cb,g_occ_pool,0,VK_QUERY_CONTROL_PRECISE_BIT);
    g_occ_active=0;
    for(unsigned i=0;i<parts;++i) {
        VkRenderPassBeginInfo ri{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
        ri.renderPass=pass; ri.framebuffer=fb; ri.renderArea.extent={8,8};
        vkCmdBeginRenderPass(F->cb,&ri,VK_SUBPASS_CONTENTS_INLINE);
        vkCmdBindPipeline(F->cb,VK_PIPELINE_BIND_POINT_GRAPHICS,graphicsPipe);
        for(unsigned j=0;j<draws;++j) vkCmdDraw(F->cb,3,1,0,0);
        vkCmdEndRenderPass(F->cb);
        if(i+1==parts) break;
        assert(xc_queries.ready());
        xc_queries.pause(F->cb);
        send();
        begin();
        if (xc::flow::keepWrites(tracked,true,true,true,false,false)) {
            VkMemoryBarrier m{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
            m.srcAccessMask=VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
            m.dstAccessMask=VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT|VK_ACCESS_COLOR_ATTACHMENT_READ_BIT;
            vkCmdPipelineBarrier(F->cb,VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,0,1,&m,0,nullptr,0,nullptr);
        } else memory_barrier(F->cb);
        xc_queries.resume(F->cb);
    }
    xc_queries.end(F->cb,0);
    g_occ_active=-1;
    constexpr uint64_t stamp=0x7856341200abcdefULL;
    if(parts>1) {
        // 对同一已结束窗口重复报告，确认第一段仍在原槽中。
        xc_queries.sum(0,0,stamp-1,false);
        xc_queries.sum(0,0,stamp,false);
    }
    gfx::Buffer pixels{};
    constexpr unsigned bytes=64*sizeof(float);
    OK(host.create_buffer(bytes,VK_BUFFER_USAGE_TRANSFER_DST_BIT,gfx::MemoryUse::GpuOnly,&pixels,"pixels"));
    VkBufferImageCopy copy{};
    copy.imageSubresource={VK_IMAGE_ASPECT_COLOR_BIT,0,0,1};
    copy.imageExtent={8,8,1};
    memory_barrier(F->cb);
    vkCmdCopyImageToBuffer(F->cb,target,VK_IMAGE_LAYOUT_GENERAL,pixels.buffer,1,&copy);
    send();
    OK(vkQueueWaitIdle(queue));
    void* values=nullptr;
    OK(vkMapMemory(d,pixels.memory,0,bytes,0,&values));
    for (unsigned i=0;i<64;++i) assert(static_cast<float*>(values)[i]==float(parts*draws));
    vkUnmapMemory(d,pixels.memory);
    host.destroy_buffer(pixels);
    uint64_t answer=0;
    if(parts==1) {
        OK(vkGetQueryPoolResults(d,g_occ_pool,0,1,8,&answer,8,VK_QUERY_RESULT_64_BIT|VK_QUERY_RESULT_WAIT_BIT));
    } else {
        void* p=nullptr;
        OK(vkMapMemory(d,xc_queries.scratch.memory,0,XcQueries::bytes,0,&p));
        auto words=static_cast<uint64_t*>(p);
        uint64_t sum=0;
        for(unsigned i=0;i<parts;++i) {
            assert(words[2*i]==draws*64u);
            sum+=words[2*i];
        }
        answer=words[XcQueries::result/8];
        assert(sum==answer && words[XcQueries::result/8+1]==stamp);
        vkUnmapMemory(d,xc_queries.scratch.memory);
    }
    return answer;
}
void carry() {
    begin();
    uint64_t fixture[6]={0xffffffffULL,11,2,22,0x100000000ULL,33};
    vkCmdUpdateBuffer(F->cb,xc_queries.scratch.buffer,0,sizeof(fixture),fixture);
    memory_barrier(F->cb);
    vkCmdBindPipeline(F->cb,VK_PIPELINE_BIND_POINT_COMPUTE,xc_queries.pipeline);
    vkCmdBindDescriptorSets(F->cb,VK_PIPELINE_BIND_POINT_COMPUTE,xc_queries.pipelineLayout,0,1,&xc_queries.set,0,nullptr);
    vkCmdDispatch(F->cb,3,1,1);
    memory_barrier(F->cb);
    send();
    OK(vkQueueWaitIdle(queue));
    void* p=nullptr;
    OK(vkMapMemory(d,xc_queries.scratch.memory,0,XcQueries::bytes,0,&p));
    assert(static_cast<uint64_t*>(p)[XcQueries::result/8]==0x200000001ULL);
    vkUnmapMemory(d,xc_queries.scratch.memory);
}
} // namespace
int main() {
    VkInstanceCreateInfo ic{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    VkInstance instance{};
    OK(vkCreateInstance(&ic,nullptr,&instance));
    uint32_t n=0;
    OK(vkEnumeratePhysicalDevices(instance,&n,nullptr));
    assert(n);
    std::vector<VkPhysicalDevice> devices(n);
    OK(vkEnumeratePhysicalDevices(instance,&n,devices.data()));
    phys=devices[0];
    VkPhysicalDeviceFeatures features{};
    vkGetPhysicalDeviceFeatures(phys,&features);
    assert(features.occlusionQueryPrecise);
    vkGetPhysicalDeviceQueueFamilyProperties(phys,&n,nullptr);
    std::vector<VkQueueFamilyProperties> families(n);
    vkGetPhysicalDeviceQueueFamilyProperties(phys,&n,families.data());
    uint32_t family=0;
    const auto both=VK_QUEUE_GRAPHICS_BIT|VK_QUEUE_COMPUTE_BIT;
    while(family<n && (families[family].queueFlags&both)!=both) ++family;
    assert(family<n);
    float priority=1;
    VkDeviceQueueCreateInfo qi{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,nullptr,0,family,1,&priority};
    VkDeviceCreateInfo di{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
    di.queueCreateInfoCount=1; di.pQueueCreateInfos=&qi;
    VkPhysicalDeviceFeatures wanted{};
    wanted.occlusionQueryPrecise=VK_TRUE;
    di.pEnabledFeatures=&wanted;
    OK(vkCreateDevice(phys,&di,nullptr,&d));
    vkGetDeviceQueue(d,family,0,&queue);
    VkCommandPoolCreateInfo cp{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    cp.queueFamilyIndex=family;
    OK(vkCreateCommandPool(d,&cp,nullptr,&pool));
    VkQueryPoolCreateInfo qc{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
    qc.queryType=VK_QUERY_TYPE_OCCLUSION; qc.queryCount=1;
    OK(vkCreateQueryPool(d,&qc,nullptr,&g_occ_pool));
    make_pass();
    xc::flow::Sample sample{};
    xc::flow::current=&sample;
    const auto base=measure(1,4000);
    const auto split=measure(10,400);
    assert(base==256000 && split==base);
    assert(measure(10,400,true)==base && measure(5,800,true)==base);
    assert(measure(17,1)==1088 && measure(2,0)==0);
    carry();
    std::puts("4000 draws: 256000 samples, 10 x 400: 256000. Max/empty/64-bit carry passed.");
    vkDestroyCommandPool(d,pool,nullptr);
    xc_queries.destroy();
    vkDestroyQueryPool(d,g_occ_pool,nullptr);
    vkDestroyPipeline(d,graphicsPipe,nullptr);
    vkDestroyPipelineLayout(d,layout,nullptr);
    vkDestroyFramebuffer(d,fb,nullptr);
    vkDestroyImageView(d,view,nullptr);
    vkDestroyImage(d,target,nullptr);
    vkFreeMemory(d,targetMemory,nullptr);
    vkDestroyRenderPass(d,pass,nullptr);
    vkDestroyDevice(d,nullptr);
    vkDestroyInstance(instance,nullptr);
}
