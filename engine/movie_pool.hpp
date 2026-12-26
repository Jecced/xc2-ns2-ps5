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
    // dav1d 需要连续虚拟地址，片源的 4K 参考帧不要求物理页相邻。
    // 整块分配失败时只在自己的预留区内映射小块，所有权一直保留到最后一次引用归还。
    struct Slot {
        void* base=nullptr;
        void* heap=nullptr;
        size_t bytes=0;
        bool busy=false;
#ifdef __PROSPERO__
        static constexpr size_t chunk=1u<<20, max_parts=24;
        struct Part {
            int64_t phys=-1;
            void* ptr=nullptr;
            size_t len=0;
        };
        Part parts[max_parts]{};
        size_t count=0;
        void* tail=nullptr;
        size_t reserved=0;
        bool unmap() noexcept {
            bool ok=true;
            if (reserved) {
                if (sceKernelMunmap(tail,reserved)) ok=false;
                else reserved=0;
            }
            for (size_t i=count;i>0;--i) {
                auto& p=parts[i-1];
                if (p.ptr && sceKernelMunmap(p.ptr,p.len)) { ok=false; continue; }
                p.ptr=nullptr;
                if (p.phys>=0 && sceKernelReleaseDirectMemory(p.phys,p.len)) ok=false;
                else p.phys=-1;
            }
            return ok;
        }
        bool acquire(size_t len) noexcept {
            int64_t phys=-1;
            if (sceKernelAllocateDirectMemory(0,sceKernelGetDirectMemorySize(),len,unit,
                                               PS5_KERNEL_DIRECT_TYPE_CPU,&phys)) return false;
            parts[count++]={phys,nullptr,len};
            return true;
        }
        bool map(size_t n) noexcept {
            constexpr int prot=PS5_KERNEL_PROT_CPU_READ|PS5_KERNEL_PROT_CPU_WRITE;
            if (acquire(n)) {
                void* ptr=nullptr;
                if (sceKernelMapDirectMemory(&ptr,n,prot,0,parts[0].phys,unit) || !ptr) return false;
                base=parts[0].ptr=ptr;
                return true;
            }
            if (n<=chunk || n>chunk*max_parts) return false;
            // 先申请物理页，实际总量不足时无需创建映射。
            for (size_t off=0;off<n;off+=chunk)
                if (!acquire(std::min(n-off,chunk))) return false;
            void* start=nullptr;
            if (sceKernelReserveVirtualRange(&start,n,0,unit) || !start) return false;
            tail=start;
            reserved=n;
            for (size_t i=0;i<count;++i) {
                auto& p=parts[i];
                void* ptr=tail;
                if (sceKernelMapDirectMemory(&ptr,p.len,prot,PS5_KERNEL_MAP_FIXED,p.phys,unit)) return false;
                p.ptr=ptr;
                if (ptr!=tail) return false;
                reserved-=p.len;
                tail=static_cast<uint8_t*>(tail)+p.len;
            }
            base=start;
            return true;
        }
#endif
        bool release() noexcept {
            if (busy) return false;
#ifdef __PROSPERO__
            // 解映射中途失败时禁止再把残缺的区间交给解码器，下一次 trim 继续回收。
            base=nullptr;
            if (!unmap()) return false;
#endif
            std::free(heap);
            *this={};
            return true;
        }
        bool allocate(size_t n) noexcept {
#ifdef __PROSPERO__
            bytes=n;
            if (map(n)) return true;
            if (!release()) return false;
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
    size_t mapped=0,peak=0,active=0,highest=0,misses=0,fallbacks=0,split=0;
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
        if (!slot || !slot->base) {
            if (!slot || !slot->allocate(n)) {
                ++self.misses;
                return DAV1D_ERR(ENOMEM);
            }
#ifdef __PROSPERO__
            if (slot->count>1) ++self.split;
#endif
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
