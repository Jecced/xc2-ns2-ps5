// SPDX-License-Identifier: GPL-3.0-or-later
// Linux 使用软件 Vulkan 设备检查实际图像读回和围栏回收，不依赖游戏资源。
#include <vulkan/vulkan.h>
#include <cassert>
#include <filesystem>
#include <fstream>
#include <vector>
#include <cstdio>
static VkDevice vk;
static VkPhysicalDevice physical;
static VkDeviceMemory memory(VkMemoryRequirements req,VkMemoryPropertyFlags flags) {
    VkPhysicalDeviceMemoryProperties props;
    vkGetPhysicalDeviceMemoryProperties(physical,&props);
    for(unsigned i=0;i<props.memoryTypeCount;++i) {
        if (!(req.memoryTypeBits&(1u<<i)) || (props.memoryTypes[i].propertyFlags&flags)!=flags) continue;
        VkMemoryAllocateInfo a{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        a.allocationSize=req.size; a.memoryTypeIndex=i;
        VkDeviceMemory m{};
        assert(vkAllocateMemory(vk,&a,nullptr,&m)==VK_SUCCESS);
        return m;
    }
    std::abort();
}
namespace nxrt::gfx {
struct Buffer {
    VkBuffer buffer{}; VkDeviceMemory mem{}; void* mapped{};
    explicit operator bool() const { return buffer; }
};
enum class MemoryUse {Readback};
struct Device {
    bool occlusion_query=true,occlusion_query_precise=false;
    Device& features() {return *this;}
    VkResult create_buffer(VkDeviceSize bytes,VkBufferUsageFlags usage,MemoryUse,Buffer* p,const char*) {
        VkBufferCreateInfo bi{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        bi.size=bytes; bi.usage=usage;
        assert(!vkCreateBuffer(vk,&bi,nullptr,&p->buffer));
        VkMemoryRequirements req;
        vkGetBufferMemoryRequirements(vk,p->buffer,&req);
        p->mem=memory(req,VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
        assert(!vkBindBufferMemory(vk,p->buffer,p->mem,0));
        return vkMapMemory(vk,p->mem,0,bytes,0,&p->mapped);
    }
    void invalidate_buffer(Buffer&) {}
    void destroy_buffer(Buffer& b) {
        vkUnmapMemory(vk,b.mem); vkDestroyBuffer(vk,b.buffer,nullptr); vkFreeMemory(vk,b.mem,nullptr);
    }
};
}
#define NXLOG_I(tag,...) do { std::printf(__VA_ARGS__);std::puts(""); } while(0)
#include "diag165_gpu.hpp"
extern "C" const char* xc3n2_ps5_writable_root() {return ".";}
int main() {
    using namespace xc165;
    assert(!xc165::select(1,0));
    arm(true);
    assert(phase(0)==1 && phase(2233000000LL)==2 && phase(6733000000LL)==3);
    assert(phase(10500000000LL)==4 && !phase(19200000000LL));
    assert(xc165::select(3,0) && !xc165::select(4,0));
    std::filesystem::create_directory("logs");
    VkInstance instance{};
    VkInstanceCreateInfo ci{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    assert(!vkCreateInstance(&ci,nullptr,&instance));
    uint32_t count=1;
    assert(!vkEnumeratePhysicalDevices(instance,&count,&physical) && count);
    float priority=1;
    VkDeviceQueueCreateInfo qi{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    qi.queueCount=1; qi.pQueuePriorities=&priority;
    VkDeviceCreateInfo di{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
    di.queueCreateInfoCount=1; di.pQueueCreateInfos=&qi;
    assert(!vkCreateDevice(physical,&di,nullptr,&vk));
    VkQueue q; vkGetDeviceQueue(vk,0,0,&q);
    VkCommandPoolCreateInfo pi{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    VkCommandPool pool;
    assert(!vkCreateCommandPool(vk,&pi,nullptr,&pool));
    VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    ai.commandPool=pool; ai.commandBufferCount=1;
    VkCommandBuffer cmd;
    assert(!vkAllocateCommandBuffers(vk,&ai,&cmd));
    VkFence fence;
    VkFenceCreateInfo fi{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    assert(!vkCreateFence(vk,&fi,nullptr,&fence));
    VkImage image;
    VkImageCreateInfo image_info{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    image_info.imageType=VK_IMAGE_TYPE_2D; image_info.extent={3840,2160,1};
    image_info.format=VK_FORMAT_R8G8B8A8_UNORM; image_info.mipLevels=image_info.arrayLayers=1;
    image_info.samples=VK_SAMPLE_COUNT_1_BIT;
    image_info.usage=VK_IMAGE_USAGE_TRANSFER_SRC_BIT|VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    assert(!vkCreateImage(vk,&image_info,nullptr,&image));
    VkMemoryRequirements req; vkGetImageMemoryRequirements(vk,image,&req);
    auto mem=memory(req,0); assert(!vkBindImageMemory(vk,image,mem,0));
    VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    assert(!vkBeginCommandBuffer(cmd,&begin));
    nxrt::gfx::Device dev;
    for(unsigned i=0;i<7;++i) {
        gpu.start(i,cmd,dev,vk);
        assert(gpu.recording==(i==6));
    }
    // 空通道应返回有效的零采样，不能与查询不可用的 -1 混淆。
    VkSubpassDescription sub{};
    sub.pipelineBindPoint=VK_PIPELINE_BIND_POINT_GRAPHICS;
    VkRenderPassCreateInfo rp{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
    rp.subpassCount=1; rp.pSubpasses=&sub;
    VkRenderPass pass;
    assert(!vkCreateRenderPass(vk,&rp,nullptr,&pass));
    VkFramebufferCreateInfo fb{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
    fb.renderPass=pass;fb.width=fb.height=fb.layers=1;
    VkFramebuffer frame;
    assert(!vkCreateFramebuffer(vk,&fb,nullptr,&frame));
    VkRenderPassBeginInfo start{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
    start.renderPass=pass;start.framebuffer=frame;start.renderArea.extent={1,1};
    vkCmdBeginRenderPass(cmd,&start,VK_SUBPASS_CONTENTS_INLINE);
    gpu.total=gpu.used=1;
    unsigned query{};
    assert(gpu.begin_query(cmd,query));
    vkCmdEndQuery(cmd,gpu.pool,query);
    vkCmdEndRenderPass(cmd);
    VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
    b.srcQueueFamilyIndex=b.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;
    b.image=image; b.subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1};
    b.newLayout=VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL; b.dstAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;
    vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,0,0,nullptr,0,nullptr,1,&b);
    VkClearColorValue red{{1,0,0,1}};
    vkCmdClearColorImage(cmd,image,b.newLayout,&red,1,&b.subresourceRange);
    b.oldLayout=b.newLayout; b.newLayout=VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    b.srcAccessMask=b.dstAccessMask; b.dstAccessMask=VK_ACCESS_TRANSFER_READ_BIT;
    vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,0,0,nullptr,0,nullptr,1,&b);
    for(char stage:std::string("WWWWWWWWWWWWCD")) {
        assert(gpu.can_copy(image_info.format,3840,2160,stage));
        gpu.copy(cmd,image,3840,2160,image_info.format,stage,1);
    }
    assert(!gpu.can_copy(image_info.format,3840,2160,'W'));
    gpu.seal(cmd,fence); gpu.flush(VK_NULL_HANDLE,dev,vk); assert(gpu.buffer);
    assert(!vkEndCommandBuffer(cmd));
    VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};si.commandBufferCount=1;si.pCommandBuffers=&cmd;
    assert(!vkQueueSubmit(q,1,&si,fence));
    assert(!vkWaitForFences(vk,1,&fence,VK_TRUE,5000000000ULL));
    gpu.flush(fence,dev,vk);assert(!gpu.buffer && !gpu.pool && !gpu.fence);
    std::ifstream in("logs/diag165-1.bin",std::ios::binary);
    std::vector<uint32_t> row(gpu.width);
    for(unsigned i=0;i<gpu.lines*gpu.maxShots;++i){
        assert(in.read(reinterpret_cast<char*>(row.data()),row.size()*4));
        for(auto v:row)assert(v==0xff0000ff);
    }
    assert(in.peek()==EOF);
    std::ifstream log("logs/diag165-1.log");
    std::string line;
    assert(std::getline(log,line) && line.find("query=1")!=std::string::npos);
    assert(std::getline(log,line) && line.ends_with("occ=0"));
    vkDestroyFramebuffer(vk,frame,nullptr);vkDestroyRenderPass(vk,pass,nullptr);
    vkDestroyImage(vk,image,nullptr);vkFreeMemory(vk,mem,nullptr);
    vkDestroyFence(vk,fence,nullptr);vkDestroyCommandPool(vk,pool,nullptr);
    vkDestroyDevice(vk,nullptr);vkDestroyInstance(instance,nullptr);
    std::puts("4K 颜色、条带上限、围栏回收和时间窗通过");
}
