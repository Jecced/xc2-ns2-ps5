// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "turn_clock.hpp"
#include <volk.h>
#include "nxrt/gfx.h"
#include "nxrt/config.h"
#include "nxrt/log.h"
#include <cstdio>
#include <cstring>
#include <memory>
#include <new>
#include <string>
#include <thread>

// 仅显式启用的开发版存档副本测试使用。每个交换槽的回读在正常围栏完成后进行。
// 在静止、旋转且未取图、旋转并取图、停止旋转四个区间使用同一时钟。
namespace xc::turn {
struct TraceRow {
    uint64_t frame,us,done_us;
    int32_t axis,pic;
    uint32_t flags,image;
    float step_s,vp[16];
    uint32_t detail; // 低两位是计划周期数，随后是无图、队列忙、重置和排队情况，高 24 位是等待微秒数。
};
static_assert(sizeof(TraceRow)==112);

struct ProbeData {
    static constexpr unsigned width=384,height=216,stride=width*height*4,limit=180;
    TraceRow rows[max_frames]{};
    unsigned count=0,images=0,ready=0,format=0;
    std::unique_ptr<unsigned char[]> pixels[limit];
    bool allocate() {
        for (auto& p:pixels) {
            p.reset(new(std::nothrow) unsigned char[stride]);
            if (!p) {
                for (auto& prev:pixels) prev.reset();
                return false;
            }
            std::memset(p.get(),0,stride);
        }
        return true;
    }
    void dump(const std::string& path) const {
        if (images!=ready) { NXLOG_W("turn","incomplete readback"); return; }
        auto* f=std::fopen(path.c_str(),"wb");
        if (!f) { NXLOG_W("turn","open failed"); return; }
        const uint32_t header[]={0x314e5254,1,sizeof(TraceRow),count,width,height,format,images,ready,0};
        bool ok=std::fwrite(header,1,sizeof(header),f)==sizeof(header) &&
                std::fwrite(rows,sizeof(TraceRow),count,f)==count;
        for (unsigned i=0;i<images && ok;++i)
            ok=std::fwrite(pixels[i].get(),1,stride,f)==stride;
        if (std::fclose(f)!=0) ok=false;
        NXLOG_I("turn","rows=%u images=%u ready=%u saved=%d",count,images,ready,int(ok));
    }
};
struct Readback {
    nxrt::gfx::Image small{};
    nxrt::gfx::Buffer host{};
    int pending=-1;
    void destroy(nxrt::gfx::Device* dev) {
        if (small) dev->destroy_image(small);
        if (host) dev->destroy_buffer(host);
        *this={};
    }
    bool prepare(nxrt::gfx::Device* dev,VkFormat format) {
        if (small && host && small.format==format) return true;
        destroy(dev);
        VkFormatProperties props{};
        vkGetPhysicalDeviceFormatProperties(dev->physical(),format,&props);
        constexpr auto features=VK_FORMAT_FEATURE_BLIT_SRC_BIT|VK_FORMAT_FEATURE_BLIT_DST_BIT|
                                VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT;
        if ((props.optimalTilingFeatures&features)!=features) return false;
        nxrt::gfx::ImageDesc desc;
        desc.format=format;
        desc.width=ProbeData::width;
        desc.height=ProbeData::height;
        desc.usage=VK_IMAGE_USAGE_TRANSFER_SRC_BIT|VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        desc.create_view=false;
        desc.name="turn sample";
        if (dev->create_image(desc,&small)!=VK_SUCCESS ||
            dev->create_buffer(ProbeData::stride,VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                nxrt::gfx::MemoryUse::Readback,&host,"turn readback")!=VK_SUCCESS || !host.mapped) {
            destroy(dev);
            return false;
        }
        return true;
    }
    void copy(VkCommandBuffer cmd,VkImage image,unsigned w,unsigned h) {
        auto set=[&](VkImage img,VkImageLayout from,VkImageLayout to,VkAccessFlags2 before,VkAccessFlags2 after) {
            VkImageMemoryBarrier2 b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
            b.image=img;
            b.oldLayout=from;
            b.newLayout=to;
            b.srcQueueFamilyIndex=b.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;
            b.subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1};
            b.srcStageMask=b.dstStageMask=VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
            b.srcAccessMask=before;
            b.dstAccessMask=after;
            VkDependencyInfo d{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
            d.imageMemoryBarrierCount=1;
            d.pImageMemoryBarriers=&b;
            vkCmdPipelineBarrier2(cmd,&d);
        };
        constexpr auto src=VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,dst=VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        constexpr auto draw=VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        constexpr auto rd=VK_ACCESS_2_TRANSFER_READ_BIT,wr=VK_ACCESS_2_TRANSFER_WRITE_BIT;
        set(image,draw,src,VK_ACCESS_2_MEMORY_WRITE_BIT,rd);
        set(small.image,VK_IMAGE_LAYOUT_UNDEFINED,dst,0,wr);
        VkImageBlit blit{};
        blit.srcSubresource=blit.dstSubresource={VK_IMAGE_ASPECT_COLOR_BIT,0,0,1};
        blit.srcOffsets[1]={int32_t(w),int32_t(h),1};
        blit.dstOffsets[1]={int32_t(ProbeData::width),int32_t(ProbeData::height),1};
        vkCmdBlitImage(cmd,image,src,small.image,dst,1,&blit,VK_FILTER_LINEAR);
        set(image,src,draw,rd,VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT|VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
        set(small.image,dst,src,wr,rd);
        VkBufferImageCopy copy{};
        copy.imageSubresource=blit.dstSubresource;
        copy.imageExtent={ProbeData::width,ProbeData::height,1};
        vkCmdCopyImageToBuffer(cmd,small.image,src,host.buffer,1,&copy);
        VkMemoryBarrier2 b{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
        b.srcStageMask=VK_PIPELINE_STAGE_2_TRANSFER_BIT;
        b.srcAccessMask=wr;
        b.dstStageMask=VK_PIPELINE_STAGE_2_HOST_BIT;
        b.dstAccessMask=VK_ACCESS_2_HOST_READ_BIT;
        VkDependencyInfo d{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        d.memoryBarrierCount=1;
        d.pMemoryBarriers=&b;
        vkCmdPipelineBarrier2(cmd,&d);
    }
};
struct TurnProbe {
    std::unique_ptr<ProbeData> data;
    bool started=false,images=false;
    TraceRow* current=nullptr;
    void reclaim(nxrt::gfx::Device* dev,Readback& slot) {
        if (slot.pending<0) return;
        if (data && slot.host.mapped && unsigned(slot.pending)<data->images) {
            dev->invalidate_buffer(slot.host);
            std::memcpy(data->pixels[slot.pending].get(),slot.host.mapped,ProbeData::stride);
            ++data->ready;
        }
        slot.pending=-1;
    }
    template<class R> void note(R& r,const float* vp) {
        current=nullptr;
        const auto us=elapsed()/1000;
        if (us<33000000) return;
        if (!started) {
            started=true;
            if (us>=end_us || !std::getenv("XC2_TURN_RUN") ||
                !nxrt::config_get_bool("ps5","bench_enabled",false)) return;
            data.reset(new(std::nothrow) ProbeData);
            if (!data) return;
            images=nxrt::config_get_bool("ps5","turn_images",false) &&
                   r.capture_supported && (r.format==VK_FORMAT_B8G8R8A8_UNORM ||
                                            r.format==VK_FORMAT_R8G8B8A8_UNORM) && data->allocate();
            data->format=r.format;
            NXLOG_I("turn","samples armed, images=%d",int(images));
        }
        if (!data) return;
        if (us>=end_us || data->count==std::size(data->rows)) {
            std::string path=std::string(std::getenv("XC2_TURN_RUN"))+"/turn.bin";
            std::thread([record=std::move(data),path]{record->dump(path);}).detach();
            return;
        }
        auto& row=data->rows[data->count++];
        current=&row;
        row.frame=r.frame_number;
        row.us=us;
        row.axis=stick.load(std::memory_order_relaxed);
        row.step_s=step.load(std::memory_order_relaxed);
        row.image=r.cur_image;
        row.pic=-1;
        if (vp) {
            row.flags=1;
            std::memcpy(row.vp,vp,sizeof(row.vp));
        }
    }
    template<class R> void sample(R& r,Readback& slot,VkCommandBuffer cmd,VkImage image) {
        if (current) current->detail=r.fg.turn_detail;
        if (!current || !images || current->us<38000000 || current->us>=59000000 ||
            data->images>=ProbeData::limit || r.format!=data->format || !r.capture_supported) return;
        if (!slot.prepare(r.dev,r.format)) { images=false; NXLOG_W("turn","readback unavailable"); return; }
        if (current->us<50000000 || !current->axis) return;
        slot.copy(cmd,image,r.extent.width,r.extent.height);
        current->pic=slot.pending=int(data->images++);
    }
    void end(bool accepted,bool generated,bool repeat) {
        if (!current) return;
        current->done_us=elapsed()/1000;
        current->flags|=unsigned(accepted)*2+unsigned(generated)*4+unsigned(repeat)*8;
        current=nullptr;
    }
};
}
