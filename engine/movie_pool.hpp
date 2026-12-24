// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <dav1d/dav1d.h>
#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <mutex>
#ifdef __PROSPERO__
#include <ps5platform/kernel.h>
#endif

namespace xc::ps5 {
// 参考帧和已交付的画面可指向同一张图。仅由 dav1d 的最后一次引用归还槽位。
struct MoviePool {
    static constexpr size_t unit=65536;
    struct Slot {
        void* base=nullptr;
        void* heap=nullptr;
        int64_t phys=-1;
        size_t bytes=0;
        bool busy=false;
        bool release() noexcept {
            if (busy) return false;
#ifdef __PROSPERO__
            if (phys>=0) {
                if (base && sceKernelMunmap(base,bytes)!=0) return false;
                base=nullptr;
                if (sceKernelReleaseDirectMemory(phys,bytes)!=0) return false;
            }
#endif
            std::free(heap);
            *this={};
            return true;
        }
        bool allocate(size_t n) noexcept {
#ifdef __PROSPERO__
            int64_t off=-1;
            if (!sceKernelAllocateDirectMemory(0,sceKernelGetDirectMemorySize(),n,unit,
                                               PS5_KERNEL_DIRECT_TYPE_CPU,&off)) {
                phys=off;
                bytes=n;
                void* ptr=nullptr;
                if (!sceKernelMapDirectMemory(&ptr,n,PS5_KERNEL_PROT_CPU_READ|PS5_KERNEL_PROT_CPU_WRITE,
                                              0,off,unit) && ptr) {
                    base=ptr;
                    return true;
                }
                if (!release()) return false;
            }
#endif
            constexpr auto mask=uintptr_t(DAV1D_PICTURE_ALIGNMENT-1);
            heap=std::malloc(n+mask);
            if (!heap) return false;
            base=reinterpret_cast<void*>((reinterpret_cast<uintptr_t>(heap)+mask)&~mask);
            bytes=n;
            return true;
        }
    };
    // 给正在解码的图像、AV1 参考图、预读画面和胶片颗粒输出保留槽位。
    Slot slots[16]{};
    std::mutex mu;
    size_t mapped=0,peak=0,active=0,highest=0,misses=0,fallbacks=0;
    void trim() noexcept {
        std::lock_guard lock(mu);
        mapped=0;
        for (auto& s:slots) if (s.bytes && !s.release()) mapped+=s.bytes;
    }
    ~MoviePool() { trim(); }
    static int get(Dav1dPicture* p,void* cookie) noexcept {
        auto& self=*static_cast<MoviePool*>(cookie);
        std::lock_guard lock(self.mu);
        if (p->p.w<=0 || p->p.h<=0 || p->p.w>8192 || p->p.h>8192) return DAV1D_ERR(EINVAL);
        // dav1d 要求整块补齐至 128 像素，色度步长在亮度行填充之前计算。
        const size_t h=(p->p.h+127)&~127;
        size_t y=((p->p.w+127)&~127)*(p->p.bpc>8?2:1);
        size_t uv=p->p.layout==DAV1D_PIXEL_LAYOUT_I400?0:y/(p->p.layout==DAV1D_PIXEL_LAYOUT_I444?1:2);
        if (!(y%1024)) y+=DAV1D_PICTURE_ALIGNMENT;
        if (uv && !(uv%1024)) uv+=DAV1D_PICTURE_ALIGNMENT;
        const size_t a=y*h,b=uv*(p->p.layout==DAV1D_PIXEL_LAYOUT_I420?h/2:h);
        const size_t n=(a+2*b+DAV1D_PICTURE_ALIGNMENT+unit-1)&~(unit-1);
        Slot* slot=nullptr;
        for (auto& s:self.slots) {
            if (s.busy) continue;
            if (s.base && s.bytes==n) { slot=&s; break; }
            const auto bytes=s.bytes;
            if (bytes && !s.release()) continue;
            slot=&s;
        }
        if (!slot || (!slot->base && !slot->allocate(n))) {
            ++self.misses;
            return DAV1D_ERR(ENOMEM);
        }
        slot->busy=true;
        self.mapped=0;
        for (auto& s:self.slots) self.mapped+=s.bytes;
        self.peak=std::max(self.peak,self.mapped);
        ++self.active;
        self.highest=std::max(self.highest,self.active);
        if (slot->heap) ++self.fallbacks;
        auto* base=static_cast<uint8_t*>(slot->base);
        p->stride[0]=y; p->stride[1]=uv;
        p->data[0]=base; p->data[1]=uv?base+a:nullptr; p->data[2]=uv?base+a+b:nullptr;
        p->allocator_data=slot;
        return 0;
    }
    static void put(Dav1dPicture* p,void* cookie) noexcept {
        auto& self=*static_cast<MoviePool*>(cookie);
        std::lock_guard lock(self.mu);
        static_cast<Slot*>(p->allocator_data)->busy=false;
        --self.active;
    }
    void configure(Dav1dSettings& settings) noexcept {
        // 单帧模式遇到少分块的影片无法喂满线程。仍由预读水位限制外部队列。
        settings.max_frame_delay=3;
        settings.allocator={this,get,put};
    }
};
}
