// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "hud_spv.inc"

namespace xc::ps5 {
// 资源全部交给 Filter 的工作区，切换显示尺寸前等待队列空闲。
class Composite {
    // 前两组给复制路径。其余按提交槽独立更新，复用前渲染器已等到该槽的栅栏。
    VkDescriptorSet sets[5]{};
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
        VkDescriptorSetLayoutBinding bindings[4]{};
        for (unsigned i=0;i<3;i++)
            bindings[i]={i,i==2 ? VK_DESCRIPTOR_TYPE_STORAGE_IMAGE : VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
                         1,VK_SHADER_STAGE_COMPUTE_BIT,nullptr};
        bindings[3]={3,VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,1,VK_SHADER_STAGE_COMPUTE_BIT,nullptr};
        VkDescriptorSetLayoutCreateInfo li{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,nullptr,0,4,bindings};
        VkDescriptorSetLayout sl{};
        check(vkCreateDescriptorSetLayout(d.dev,&li,nullptr,&sl));
        d.layouts.push_back(sl);
        VkPipelineLayoutCreateInfo pl{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,nullptr,0,1,&sl};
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
        const uint32_t count=scaled ? 5 : 2;
        VkDescriptorPoolSize ps[]{{VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,count},{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,3*count}};
        VkDescriptorPoolCreateInfo pool{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,nullptr,0,count,2,ps};
        check(vkCreateDescriptorPool(d.dev,&pool,nullptr,&d.pool));
        VkDescriptorSetLayout layouts[]{sl,sl,sl,sl,sl};
        VkDescriptorSetAllocateInfo alloc{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,nullptr,d.pool,count,layouts};
        check(vkAllocateDescriptorSets(d.dev,&alloc,sets));
        for(unsigned j=0;j<count;j++) {
            unsigned indices[]{scaled?4u:j,3,scaled?5u:2u};
            VkDescriptorImageInfo info[4]{};
            VkWriteDescriptorSet writes[4]{};
            for(unsigned i=0;i<3;i++) {
                info[i].imageView=im[indices[i]].view;
                if (i<2) info[i].sampler=sampler;
                info[i].imageLayout=VK_IMAGE_LAYOUT_GENERAL;
                writes[i]={VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,nullptr,sets[j],i,0,1,
                           bindings[i].descriptorType,info+i};
            }
            // 等尺寸时着色器不采样，绑定只读图像以避免输出别名。
            info[3]={sampler,im[scaled?2:3].view,VK_IMAGE_LAYOUT_GENERAL};
            writes[3]={VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,nullptr,sets[j],3,0,1,
                       VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,info+3};
            vkUpdateDescriptorSets(d.dev,4,writes,0,nullptr);
        }
    }
    void direct(VkCommandBuffer cb,unsigned slot,Size extent,VkImageView scene,VkImageView full) {
        VkDescriptorImageInfo inputs[]{{sampler,scene,VK_IMAGE_LAYOUT_GENERAL},
                                       {sampler,full,VK_IMAGE_LAYOUT_GENERAL}};
        VkWriteDescriptorSet writes[2]{};
        for(unsigned i=0;i<2;++i)
            writes[i]={VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,nullptr,sets[2+slot],i,0,1,
                       VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,inputs+i};
        vkUpdateDescriptorSets(device,2,writes,0,nullptr);
        apply(cb,2+slot,extent);
    }
    void apply(VkCommandBuffer cb,unsigned current,Size work) {
        vkCmdBindPipeline(cb,VK_PIPELINE_BIND_POINT_COMPUTE,shader);
        vkCmdBindDescriptorSets(cb,VK_PIPELINE_BIND_POINT_COMPUTE,layout,0,1,sets+current,0,nullptr);
        vkCmdDispatch(cb,(work.w+7)/8,(work.h+7)/8,1);
    }
};
}
