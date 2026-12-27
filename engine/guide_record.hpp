// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#ifdef VK_NO_PROTOTYPES
#include <volk.h>
#else
#include <vulkan/vulkan.h>
#endif
#include "guide_spv.inc"

namespace xc::ps5 {
struct GuideParams {
    float size[2],depth_base[2],depth_ratio[2],motion_base[2],motion_ratio[2],scale[2],bias[2],jitter[2];
    uint32_t inverted,flip;
};
static_assert(sizeof(GuideParams)==72);

// 只持有计算管线。输入视图和描述符集归当前提交槽所有，不留到送显时重新采样。
struct GuidePipeline {
    VkDescriptorSetLayout sets{};
    VkPipelineLayout layout{};
    VkPipeline shader{};
    VkSampler sampler{};
    void destroy(VkDevice dev) {
        if (shader) vkDestroyPipeline(dev,shader,nullptr);
        if (layout) vkDestroyPipelineLayout(dev,layout,nullptr);
        if (sets) vkDestroyDescriptorSetLayout(dev,sets,nullptr);
        if (sampler) vkDestroySampler(dev,sampler,nullptr);
        *this={};
    }
    bool create(VkDevice dev) {
        auto fail=[&] { destroy(dev); return false; };
        VkSamplerCreateInfo si{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
        si.addressModeU=si.addressModeV=si.addressModeW=VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        if (vkCreateSampler(dev,&si,nullptr,&sampler)!=VK_SUCCESS) return false;
        VkDescriptorSetLayoutBinding b[3]{};
        for (unsigned i=0;i<3;i++)
            b[i]={i,i==2?VK_DESCRIPTOR_TYPE_STORAGE_IMAGE:VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
                  1,VK_SHADER_STAGE_COMPUTE_BIT,nullptr};
        VkDescriptorSetLayoutCreateInfo dl{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,nullptr,0,3,b};
        if (vkCreateDescriptorSetLayout(dev,&dl,nullptr,&sets)!=VK_SUCCESS) return fail();
        VkPushConstantRange range{VK_SHADER_STAGE_COMPUTE_BIT,0,sizeof(GuideParams)};
        VkPipelineLayoutCreateInfo pl{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,nullptr,0,1,&sets,1,&range};
        if (vkCreatePipelineLayout(dev,&pl,nullptr,&layout)!=VK_SUCCESS) return fail();
        VkShaderModuleCreateInfo mod{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,nullptr,0,
                                    sizeof xc_guide,reinterpret_cast<const uint32_t*>(xc_guide)};
        VkShaderModule module{};
        if (vkCreateShaderModule(dev,&mod,nullptr,&module)!=VK_SUCCESS) return fail();
        VkComputePipelineCreateInfo ci{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
        ci.stage={VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,nullptr,0,VK_SHADER_STAGE_COMPUTE_BIT,module,"main"};
        ci.layout=layout;
        auto r=vkCreateComputePipelines(dev,VK_NULL_HANDLE,1,&ci,nullptr,&shader);
        vkDestroyShaderModule(dev,module,nullptr);
        if (r!=VK_SUCCESS) return fail();
        return true;
    }
    void dispatch(VkDevice dev,VkCommandBuffer cb,VkDescriptorSet set,VkExtent2D extent,
                  VkImageView depth,VkImageLayout dl,VkImageView velocity,VkImageLayout vl,
                  VkImageView field,const GuideParams& params) {
        VkDescriptorImageInfo info[]{{sampler,depth,dl},{sampler,velocity,vl},{VK_NULL_HANDLE,field,VK_IMAGE_LAYOUT_GENERAL}};
        VkWriteDescriptorSet writes[3]{};
        for (unsigned i=0;i<3;i++)
            writes[i]={VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,nullptr,set,i,0,1,
                       i==2?VK_DESCRIPTOR_TYPE_STORAGE_IMAGE:VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,info+i};
        vkUpdateDescriptorSets(dev,3,writes,0,nullptr);
        vkCmdBindPipeline(cb,VK_PIPELINE_BIND_POINT_COMPUTE,shader);
        vkCmdBindDescriptorSets(cb,VK_PIPELINE_BIND_POINT_COMPUTE,layout,0,1,&set,0,nullptr);
        vkCmdPushConstants(cb,layout,VK_SHADER_STAGE_COMPUTE_BIT,0,sizeof params,&params);
        vkCmdDispatch(cb,(extent.width+7)/8,(extent.height+7)/8,1);
    }
};
}
