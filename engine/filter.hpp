// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <xc/generator.hpp>
#include "../src/lsfg/bridge.h"
#include <memory>
#include "composite.hpp"

namespace xc::ps5 {
// 持有整个交换链周期的工作图像。销毁前调用方先让提交队列空闲。
class Filter {
    std::unique_ptr<swls::Device> arena;
    Image surfaces[6]{};
    Size display{};
    bool merged{};
    Composite composite;
    bool first = true;
    unsigned current = 0;
    Size work{};
    VkImageLayout sampled{};
    const char* phase="idle";
    int error{};

    static VkImageMemoryBarrier barrier(VkImage im, VkImageLayout old, VkImageLayout next) {
        constexpr auto rw = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
        return {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, nullptr,
            old == VK_IMAGE_LAYOUT_UNDEFINED ? 0u : rw,
            next == VK_IMAGE_LAYOUT_PRESENT_SRC_KHR ? 0u : rw, old,next,
            VK_QUEUE_FAMILY_IGNORED,VK_QUEUE_FAMILY_IGNORED,im,{VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1}};
    }
    static void transition(VkCommandBuffer cb, VkImage im, VkImageLayout old, VkImageLayout next) {
        const auto b=barrier(im,old,next);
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
    const char* stage() const { return phase; }
    int result() const { return error; }
    bool change(Settings next,const char* file) {
        if (!arena || next.workspace!=work || !switch_backend(next,file)) return false;
        // 丢弃旧布局下的历史，两张输入由新算法从第一帧重新填充。
        sampled=next.method==Method::lsfg ? VK_IMAGE_LAYOUT_GENERAL : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        current=0;
        first=true;
        merged=false;
        return true;
    }
    bool open(VkPhysicalDevice gpu,VkDevice dev,Settings cfg,bool lsfg,const char* path,Size output={},
              bool direct_hud=false) {
        phase="parameters";
        error=0;
        if (arena || cfg.method==Method::off || !cfg.workspace.valid() ||
            (cfg.method==Method::lsfg && !lsfg)) return false;
        work=cfg.workspace;
        display=output.valid()?output:work;
        sampled=cfg.method==Method::lsfg ? VK_IMAGE_LAYOUT_GENERAL : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,nullptr,0,VK_IMAGE_TYPE_2D,
            VK_FORMAT_R8G8B8A8_UNORM,{work.w,work.h,1},1,1,VK_SAMPLE_COUNT_1_BIT,VK_IMAGE_TILING_OPTIMAL,
            VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT |
            VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_STORAGE_BIT,VK_SHARING_MODE_EXCLUSIVE};
        try {
            phase="surfaces";
            arena=std::make_unique<swls::Device>(gpu,dev,swls::Surface{},swls::Surface{});
            for(unsigned i=0;i<(display==work?4u:6u);++i) {
                auto& f=surfaces[i];
                if (i==3) ci.extent={display.w,display.h,1};
                // 可直接采样的交换链只用原尺寸输出图，无需两张 4K 输入副本。
                if (direct_hud && display!=work && (i==3 || i==4)) continue;
                auto img=arena->CreateImage(ci);
                f={*img,*swls::CreateWrappedImageView(*arena,img,ci.format)};
            }
            phase="composite";
            composite.create(*arena,surfaces,display!=work);
            phase="backend";
            if (configure({gpu,dev,surfaces[0],surfaces[1],surfaces[2],lsfg},cfg,path)) return true;
        } catch (VkResult e) { error=int(e); }
          catch (...) { error=-1; }
        close();
        return false;
    }
    void close() {
        if (arena) shutdown();
        arena.reset();
        for (auto& f:surfaces) f={};
        current=0;
        first=true;
    }
    bool capture(VkCommandBuffer cb,unsigned slot,VkImage color,Size extent,Sample sample,
                 VkImageLayout layout=VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,VkImage scene=VK_NULL_HANDLE,
                 Reserve reserve=nullptr,void* arg=nullptr,
                 VkImageView scene_view={},VkImageView color_view={},VkImageView guide={}) {
        if (first) {
            for (int i=0;i<3;i++)
                transition(cb,surfaces[i].image,VK_IMAGE_LAYOUT_UNDEFINED,i==2 ? VK_IMAGE_LAYOUT_GENERAL : sampled);
            first=false;
        }
        unsigned index=current;
        auto transfer=[&](VkImage from,VkImageLayout src,VkImage to,VkImageLayout old,VkImageLayout end,Size a,Size b) {
            // 源图和目标图不重叠。把同一侧的布局转换并列提交，保留跨帧读写依赖。
            constexpr auto read=VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
            constexpr auto write=VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
            constexpr auto all=VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
            constexpr auto blit=VK_PIPELINE_STAGE_TRANSFER_BIT;
            VkImageMemoryBarrier before[]={barrier(from,src,read),barrier(to,old,write)};
            before[0].dstAccessMask=VK_ACCESS_TRANSFER_READ_BIT;
            before[1].dstAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;
            vkCmdPipelineBarrier(cb,all,blit,0,0,nullptr,0,nullptr,2,before);
            copy(cb,from,a,to,b);
            VkImageMemoryBarrier after[]={barrier(from,read,src),barrier(to,write,end)};
            after[0].srcAccessMask=VK_ACCESS_TRANSFER_READ_BIT;
            after[1].srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;
            vkCmdPipelineBarrier(cb,blit,all,0,0,nullptr,0,nullptr,2,after);
        };
        if (!sample.repeated) {
            VkImage in=surfaces[index].image;
            // 跟随场景的血条、等级和任务标记必须和角色使用同一对画面。
            // 干净场景只用来识别需要按原分辨率贴回的固定界面。
            transfer(color,layout,in,sampled,sampled,extent,work);
            current^=1;
        }
        // 上一帧算完但没有空闲交换链图像时也要保护输出写入。
        transition(cb,surfaces[2].image,VK_IMAGE_LAYOUT_GENERAL,VK_IMAGE_LAYOUT_GENERAL);
        bool made=record(cb,slot,index,sample,reserve,arg);
        const bool direct=extent==display && scene_view && color_view;
        // 切换场景时若视图暂时缺失，沿用整帧输入，不能向空图像发复制命令。
        if (display!=work && !direct && !surfaces[3].image) scene=VK_NULL_HANDLE;
        const bool combine=made && slot<3 && (scene || guide);
        merged=combine && display!=work;
        if (combine) {
            constexpr auto general=VK_IMAGE_LAYOUT_GENERAL;
            constexpr auto empty=VK_IMAGE_LAYOUT_UNDEFINED;
            // 两种后端读取历史图的布局不同，合成阶段统一为 GENERAL。
            auto history=[&](VkImageLayout from,VkImageLayout to) {
                if (from==to) return;
                VkImageMemoryBarrier both[]={barrier(surfaces[0].image,from,to),
                                              barrier(surfaces[1].image,from,to)};
                vkCmdPipelineBarrier(cb,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
                                     0,0,nullptr,0,nullptr,2,both);
            };
            history(sampled,general);
            // 原尺寸逐像素采样。仅接受同一帧、同尺寸的可采样 SDR 视图。
            if (!scene) {
                transition(cb,surfaces[2].image,general,general);
                if (merged) transition(cb,surfaces[5].image,empty,general);
                composite.apply(cb,slot,display,index,false,guide);
            } else if (merged && direct) {
                VkImageMemoryBarrier inputs[]={barrier(color,layout,general),
                    barrier(surfaces[2].image,general,general),barrier(surfaces[5].image,empty,general)};
                vkCmdPipelineBarrier(cb,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                                     0,0,nullptr,0,nullptr,3,inputs);
                composite.apply(cb,slot,display,index,true,guide,scene_view,color_view);
                transition(cb,color,general,layout);
            } else if (merged) {
                transfer(color,layout,surfaces[3].image,empty,general,extent,display);
                // 两张原尺寸输入保留细字边缘。只放大生成的场景，最后按输出像素合成。
                transfer(scene,general,surfaces[4].image,empty,general,extent,display);
                // 放大与界面合成只写一遍输出图，省去整屏中间放大。
                transition(cb,surfaces[2].image,general,general);
                transition(cb,surfaces[5].image,empty,general);
                composite.apply(cb,slot,display,index,true,guide);
            } else {
                transfer(scene,general,surfaces[3].image,empty,general,extent,work);
                transition(cb,surfaces[2].image,general,general);
                composite.apply(cb,slot,work,index,true,guide);
            }
            history(general,sampled);
        }
        return made;
    }
    void output(VkCommandBuffer cb,VkImage dst,Size extent,VkImageLayout end=VK_IMAGE_LAYOUT_PRESENT_SRC_KHR) {
        VkImage out=surfaces[merged?5:2].image;
        transition(cb,out,VK_IMAGE_LAYOUT_GENERAL,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
        transition(cb,dst,VK_IMAGE_LAYOUT_UNDEFINED,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        copy(cb,out,merged?display:work,dst,extent);
        transition(cb,out,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,VK_IMAGE_LAYOUT_GENERAL);
        transition(cb,dst,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,end);
    }
};
}
