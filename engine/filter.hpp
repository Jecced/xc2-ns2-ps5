// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <xc/generator.hpp>
#include "../src/lsfg/bridge.h"
#include <memory>

namespace xc::ps5 {
// 持有整个交换链周期的工作图像。销毁前调用方先让提交队列空闲。
class Filter {
    std::unique_ptr<swls::Device> arena;
    Image surfaces[3]{};
    bool first = true;
    unsigned current = 0;
    Size work{};
    VkImageLayout sampled{};

    static void transition(VkCommandBuffer cb, VkImage im, VkImageLayout old, VkImageLayout next) {
        constexpr auto rw = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
        VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, nullptr,
            old == VK_IMAGE_LAYOUT_UNDEFINED ? 0u : rw,
            next == VK_IMAGE_LAYOUT_PRESENT_SRC_KHR ? 0u : rw, old,next,
            VK_QUEUE_FAMILY_IGNORED,VK_QUEUE_FAMILY_IGNORED,im,{VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1}};
        vkCmdPipelineBarrier(cb,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
                             0,0,nullptr,0,nullptr,1,&b);
    }
    static void copy(VkCommandBuffer cb,VkImage from,Size a,VkImage to,Size b) {
        const VkImageSubresourceLayers layer{VK_IMAGE_ASPECT_COLOR_BIT,0,0,1};
        VkImageBlit blit{layer,{{},{int32_t(a.w),int32_t(a.h),1}},
                         layer,{{},{int32_t(b.w),int32_t(b.h),1}}};
        vkCmdBlitImage(cb,from,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                       to,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,1,&blit,VK_FILTER_LINEAR);
    }
public:
    bool open(VkPhysicalDevice gpu,VkDevice dev,Settings cfg,bool lsfg,const char* path) {
        if (arena || cfg.method==Method::off || !cfg.workspace.valid() ||
            (cfg.method==Method::lsfg && !lsfg)) return false;
        work=cfg.workspace;
        sampled=cfg.method==Method::lsfg ? VK_IMAGE_LAYOUT_GENERAL : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,nullptr,0,VK_IMAGE_TYPE_2D,
            VK_FORMAT_R8G8B8A8_UNORM,{work.w,work.h,1},1,1,VK_SAMPLE_COUNT_1_BIT,VK_IMAGE_TILING_OPTIMAL,
            VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT |
            VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_STORAGE_BIT,VK_SHARING_MODE_EXCLUSIVE};
        try {
            arena=std::make_unique<swls::Device>(gpu,dev,swls::Surface{},swls::Surface{});
            for(auto& f:surfaces) {
                auto img=arena->CreateImage(ci);
                f={*img,*swls::CreateWrappedImageView(*arena,img,ci.format)};
            }
            if (configure({gpu,dev,surfaces[0],surfaces[1],surfaces[2],lsfg},cfg,path)) return true;
        } catch (...) {}
        close();
        return false;
    }
    void close() {
        if (arena) shutdown();
        arena.reset();
        current=0;
        first=true;
    }
    bool capture(VkCommandBuffer cb,unsigned slot,VkImage color,Size extent,Sample sample,
                 VkImageLayout layout=VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL) {
        if (first) {
            for (int i=0;i<3;i++)
                transition(cb,surfaces[i].image,VK_IMAGE_LAYOUT_UNDEFINED,i==2 ? VK_IMAGE_LAYOUT_GENERAL : sampled);
            first=false;
        }
        unsigned index=current;
        if (!sample.repeated) {
            VkImage in=surfaces[index].image;
            transition(cb,color,layout,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
            transition(cb,in,sampled,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
            copy(cb,color,extent,in,work);
            transition(cb,in,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,sampled);
            transition(cb,color,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,layout);
            current^=1;
        }
        // 上一帧算完但没有空闲交换链图像时也要保护输出写入。
        transition(cb,surfaces[2].image,VK_IMAGE_LAYOUT_GENERAL,VK_IMAGE_LAYOUT_GENERAL);
        return record(cb,slot,index,sample);
    }
    void output(VkCommandBuffer cb,VkImage dst,Size extent,VkImageLayout end=VK_IMAGE_LAYOUT_PRESENT_SRC_KHR) {
        VkImage out=surfaces[2].image;
        transition(cb,out,VK_IMAGE_LAYOUT_GENERAL,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
        transition(cb,dst,VK_IMAGE_LAYOUT_UNDEFINED,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        copy(cb,out,work,dst,extent);
        transition(cb,out,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,VK_IMAGE_LAYOUT_GENERAL);
        transition(cb,dst,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,end);
    }
};
}
