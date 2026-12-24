// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "diag165_state.hpp"
#include "nxrt/gfx.h"
#include "nxrt/log.h"
#include <cstdio>
#include <cstring>
#include <algorithm>
extern "C" const char* xc3n2_ps5_writable_root(void);

namespace xc165 {
// 只在渲染线程运行。一个在途帧，由原有的呈现围栏回收，不插入设备空闲等待。
struct Gpu {
    static constexpr unsigned maxDraw=4096, maxShots=14, width=1536, lines=192;
    static constexpr unsigned stride=width*lines*4;
    struct Draw {
        unsigned id,window,blend,mask,test,write,depth,query;
        int sc[4]; float vp[4];
        char vs[13],fs[13];
    };
    struct Shot {
        unsigned draw,id,w,h,format;
        char stage;
    };
    Draw draws[maxDraw]{};
    Shot shots[maxShots]{};
    uint64_t samples[maxDraw]{};
    nxrt::gfx::Buffer buffer{};
    VkQueryPool pool{};
    VkFence fence{};
    unsigned phase_id{},serial{},used{},queries{},images{},total{},window_draws{},begin_tick{};
    bool recording{},precise{};
    Trigger trigger;
    void start(uint64_t frame,VkCommandBuffer cb,nxrt::gfx::Device& dev,VkDevice vk) {
        unsigned id=trigger.submit(frame,recording || fence);
        if (!id) return;
        phase_id=id; serial=sequence; begin_tick=tick;
        used=queries=images=total=window_draws=0;
        recording=true;
        VkQueryPoolCreateInfo desc{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
        desc.queryType=VK_QUERY_TYPE_OCCLUSION;
        desc.queryCount=maxDraw;
        if (dev.features().occlusion_query && vkCreateQueryPool(vk,&desc,nullptr,&pool)==VK_SUCCESS)
            vkCmdResetQueryPool(cb,pool,0,maxDraw);
        else pool=VK_NULL_HANDLE;
        precise=dev.features().occlusion_query_precise;
        // 第三档只查询，不拆分游戏绘制通道，用于排除中途截帧引入的差异。
        const unsigned cap=id==3?2:maxShots;
        if (dev.create_buffer(cap*stride,VK_BUFFER_USAGE_TRANSFER_DST_BIT,nxrt::gfx::MemoryUse::Readback,
                              &buffer,"xc2 diagnostic")!=VK_SUCCESS) buffer={};
        NXLOG_I("xc2.d165","gpu begin sample=%u seq=%u t=%u query=%d strips=%d",id,serial,begin_tick,int(bool(pool)),int(bool(buffer)));
    }
    bool begin_query(VkCommandBuffer cb,unsigned& q) {
        if (!recording || !pool || !used || total>maxDraw || queries>=maxDraw) return false;
        q=queries++;
        draws[used-1].query=q;
        vkCmdBeginQuery(cb,pool,q,precise?VK_QUERY_CONTROL_PRECISE_BIT:0);
        return true;
    }
    bool can_copy(VkFormat fmt,unsigned w,unsigned h,char stage) const {
        if (!recording || !buffer || !buffer.mapped || w<640 || h<384 || w>8192 || h>8192) return false;
        if (stage=='W' && (phase_id==3 || images>=maxShots-2)) return false;
        if (images>=(phase_id==3?2:maxShots)) return false;
        return fmt==VK_FORMAT_B8G8R8A8_UNORM || fmt==VK_FORMAT_B8G8R8A8_SRGB ||
               fmt==VK_FORMAT_R8G8B8A8_UNORM || fmt==VK_FORMAT_R8G8B8A8_SRGB ||
               fmt==VK_FORMAT_A2B10G10R10_UNORM_PACK32 || fmt==VK_FORMAT_A2R10G10B10_UNORM_PACK32;
    }
    // 上下各取中央区域的 96 条扫描线，保留翻转前后的字幕区域，不读回整个 4K 帧。
    void copy(VkCommandBuffer cb,VkImage image,unsigned w,unsigned h,VkFormat fmt,char stage,unsigned id) {
        VkBufferImageCopy rows[lines]{};
        const unsigned span=std::min(w,width);
        for (unsigned i=0;i<lines;++i) {
            unsigned y=(i%(lines/2))*h/(lines*2);
            if (i>=lines/2) y=h-1-(lines-1-i)*h/(lines*2);
            rows[i].bufferOffset=images*stride+4*i*span;
            rows[i].imageSubresource={VK_IMAGE_ASPECT_COLOR_BIT,0,0,1};
            rows[i].imageOffset={int((w-span)/2),int(y),0};
            rows[i].imageExtent={span,1,1};
        }
        vkCmdCopyImageToBuffer(cb,image,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,buffer.buffer,lines,rows);
        shots[images++]={total,id,w,h,unsigned(fmt),stage};
    }
    void seal(VkCommandBuffer cb,VkFence slot) {
        if (!recording) return;
        if (images) {
            VkMemoryBarrier mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
            mb.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;
            mb.dstAccessMask=VK_ACCESS_HOST_READ_BIT;
            vkCmdPipelineBarrier(cb,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_HOST_BIT,0,1,&mb,0,nullptr,0,nullptr);
        }
        recording=false;
        fence=slot;
    }
    void flush(VkFence slot,nxrt::gfx::Device& dev,VkDevice vk) {
        if (!fence || slot!=fence) return;
        const bool ok=queries && vkGetQueryPoolResults(vk,pool,0,queries,queries*sizeof(uint64_t),samples,
                                                     sizeof(uint64_t),VK_QUERY_RESULT_64_BIT)==VK_SUCCESS;
        if (images) dev.invalidate_buffer(buffer);
        char path[512];
        auto open=[&](const char* suffix) {
            int n=std::snprintf(path,sizeof path,"%s/logs/diag165-%u.%s",xc3n2_ps5_writable_root(),phase_id,suffix);
            return n>0 && size_t(n)<sizeof path?std::fopen(path,"wb"):nullptr;
        };
        bool saved=true;
        if (auto* bin=open("bin")) {
            for (unsigned i=0;i<images;++i) {
                unsigned bytes=std::min(width,shots[i].w)*lines*4;
                auto p=static_cast<uint8_t*>(buffer.mapped)+i*stride;
                if (std::fwrite(p,1,bytes,bin)!=bytes) { saved=false; break; }
            }
            if (std::fclose(bin)) saved=false;
        } else saved=false;
        if (auto* log=open("log")) {
            std::fprintf(log,"sample=%u seq=%u t=%u draws=%u kept=%u window=%u images=%u query=%d precise=%d data=%d\n",
                         phase_id,serial,begin_tick,total,used,window_draws,images,int(ok),int(precise),int(saved));
            for (unsigned i=0;i<used;++i) {
                auto& d=draws[i];
                std::fprintf(log,"draw=%u rt=%u win=%u vs=%s fs=%s blend=%x mask=%x z=%u,%u,%u vp=%.1f,%.1f,%.1f,%.1f sc=%d,%d,%d,%d occ=%lld\n",
                    i+1,d.id,d.window,d.vs,d.fs,d.blend,d.mask,d.test,d.write,d.depth,
                    double(d.vp[0]),double(d.vp[1]),double(d.vp[2]),double(d.vp[3]),d.sc[0],d.sc[1],d.sc[2],d.sc[3],
                    ok && d.query<queries?static_cast<long long>(samples[d.query]):-1LL);
            }
            for (unsigned i=0;i<images;++i) {
                auto& s=shots[i];
                std::fprintf(log,"strip=%u stage=%c draw=%u rt=%u w=%u h=%u fmt=%u\n",i,s.stage,s.draw,s.id,s.w,s.h,s.format);
            }
            if (std::ferror(log)) saved=false;
            if (std::fclose(log)) saved=false;
        } else saved=false;
        NXLOG_I("xc2.d165","gpu done sample=%u t=%u draws=%u window=%u strips=%u queries=%u ready=%d saved=%d",
                phase_id,begin_tick,total,window_draws,images,queries,int(ok),int(saved));
        if (pool) vkDestroyQueryPool(vk,pool,nullptr);
        if (buffer) dev.destroy_buffer(buffer);
        buffer={}; pool=VK_NULL_HANDLE; fence=VK_NULL_HANDLE;
    }
};
inline Gpu gpu;
}
