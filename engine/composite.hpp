// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "hud_spv.inc"

namespace xc::ps5 {
// 资源全部交给 Filter 的工作区，切换显示尺寸前等待队列空闲。
class Composite {
    // 每个提交槽有独立的描述符。更新前渲染器已经等过该槽的栅栏。
    VkDescriptorSet sets[3]{};
    VkImageView views[6]{};
    bool enlarged{};
    VkSampler sampler{};
    VkDevice device{};
    VkPipelineLayout layout{};
    VkPipeline shader{};
    static void check(VkResult r) { if (r!=VK_SUCCESS) throw r; }
public:
    void create(swls::Device& d,const Image (&im)[6],bool scaled) {
        VkSamplerCreateInfo si{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
        si.magFilter=si.minFilter=VK_FILTER_LINEAR;
        si.addressModeU=si.addressModeV=si.addressModeW=VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        device=d.dev;
        sampler=*d.CreateSampler(si);
        VkDescriptorSetLayoutBinding bindings[7]{};
        for (unsigned i=0;i<7;i++)
            bindings[i]={i,i==2 ? VK_DESCRIPTOR_TYPE_STORAGE_IMAGE : VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
                         1,VK_SHADER_STAGE_COMPUTE_BIT,nullptr};
        VkDescriptorSetLayoutCreateInfo li{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,nullptr,0,7,bindings};
        VkDescriptorSetLayout sl{};
        check(vkCreateDescriptorSetLayout(d.dev,&li,nullptr,&sl));
        d.layouts.push_back(sl);
        VkPushConstantRange range{VK_SHADER_STAGE_COMPUTE_BIT,0,sizeof(uint32_t)};
        VkPipelineLayoutCreateInfo pl{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,nullptr,0,1,&sl,1,&range};
        check(vkCreatePipelineLayout(d.dev,&pl,nullptr,&layout));
        d.playouts.push_back(layout);
        VkShaderModuleCreateInfo mod{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,nullptr,0,
                                    sizeof xc_hud,reinterpret_cast<const uint32_t*>(xc_hud)};
        VkShaderModule module{};
        check(vkCreateShaderModule(d.dev,&mod,nullptr,&module));
        d.modules.emplace(0,module);
        VkComputePipelineCreateInfo ci{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
        ci.stage={VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,nullptr,0,VK_SHADER_STAGE_COMPUTE_BIT,module,"main"};
        ci.layout=layout;
        const VkBool32 upscale=scaled;
        VkSpecializationMapEntry entry{0,0,sizeof upscale};
        VkSpecializationInfo spec{1,&entry,sizeof upscale,&upscale};
        ci.stage.pSpecializationInfo=&spec;
        check(vkCreateComputePipelines(d.dev,VK_NULL_HANDLE,1,&ci,nullptr,&shader));
        d.pipelines.push_back(shader);
        const uint32_t count=3;
        VkDescriptorPoolSize ps[]{{VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,count},{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,6*count}};
        VkDescriptorPoolCreateInfo pool{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,nullptr,0,count,2,ps};
        check(vkCreateDescriptorPool(d.dev,&pool,nullptr,&d.pool));
        VkDescriptorSetLayout layouts[]{sl,sl,sl};
        VkDescriptorSetAllocateInfo alloc{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,nullptr,d.pool,count,layouts};
        check(vkAllocateDescriptorSets(d.dev,&alloc,sets));
        enlarged=scaled;
        for (unsigned i=0;i<6;i++) views[i]=im[i].view;
    }
    void apply(VkCommandBuffer cb,unsigned slot,Size work,unsigned current,bool split,
               VkImageView guide={},VkImageView scene={},VkImageView full={}) {
        // 没有独立界面或速度场时绑定有效的只读占位，着色器按标志跳过这些输入。
        auto next=views[current],prev=views[current^1u];
        if (!scene) scene=views[enlarged?4:3];
        if (!full) full=enlarged?views[3]:next;
        VkImageView src[]{split?scene:next,split?full:next,views[enlarged?5:2],
                          enlarged?views[2]:next,prev,next,guide?guide:next};
        VkDescriptorImageInfo info[7]{};
        VkWriteDescriptorSet writes[7]{};
        for (unsigned i=0;i<7;i++) {
            info[i]={i==2?VK_NULL_HANDLE:sampler,src[i],VK_IMAGE_LAYOUT_GENERAL};
            writes[i]={VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,nullptr,sets[slot],i,0,1,
                i==2?VK_DESCRIPTOR_TYPE_STORAGE_IMAGE:VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,info+i};
        }
        vkUpdateDescriptorSets(device,7,writes,0,nullptr);
        uint32_t flags=(split?1u:0u)|(guide?2u:0u);
        vkCmdBindPipeline(cb,VK_PIPELINE_BIND_POINT_COMPUTE,shader);
        vkCmdBindDescriptorSets(cb,VK_PIPELINE_BIND_POINT_COMPUTE,layout,0,1,sets+slot,0,nullptr);
        vkCmdPushConstants(cb,layout,VK_SHADER_STAGE_COMPUTE_BIT,0,sizeof flags,&flags);
        vkCmdDispatch(cb,(work.w+7)/8,(work.h+7)/8,1);
    }
};
}
