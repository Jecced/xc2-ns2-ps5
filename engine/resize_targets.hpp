// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstddef>
#include <cstdint>

namespace xc::ps5 {
inline constexpr int render_steps[]={720,828,936,1080,1224,1332,1440};
// 游戏的自动档会在多个尺寸之间来回调整，只在退出整个自动档后回收这一组。
inline constexpr unsigned auto_level=1u<<(sizeof(render_steps)/sizeof(*render_steps));
inline constexpr uint32_t auto_widths[]={1280,1216,1120,1024,960};
constexpr unsigned step_bit(unsigned height) {
    for (unsigned i=0;i<sizeof(render_steps)/sizeof(*render_steps);++i)
        if (height==unsigned(render_steps[i])) return 1u<<i;
    return 0;
}

// 记录送显时已观测到的主视图。游戏确认变更前，不能把菜单请求当作实际分辨率。
struct ResizeHistory {
    unsigned active{},old{},frames{};
    static constexpr unsigned grace=8;
    void observe(uint64_t extent,bool automatic) {
        const uint32_t w=uint32_t(extent>>32), h=uint32_t(extent);
        const unsigned bit=automatic?auto_level:step_bit(h);
        if (!w || !h || (automatic ? (w>1280 || h>720) : (!bit || w!=h/9*16))) return;
        if (bit!=active) {
            old=(old|active)&~bit;
            active=bit;
            frames=0;
        }
        if (old && frames<grace) ++frames;
    }
    unsigned take() {
        if (frames<grace) return 0;
        const auto mask=old;
        old=0;
        return mask;
    }
};

// 同一条后处理路径有时将半高向上对齐到 8。只收已退出档位的附件，
// 共享尺寸（如 1440p 的半幅和动态档 720p）还要检查最近的读写。
constexpr bool target_size(uint32_t w,uint32_t h,uint32_t x,uint32_t y) {
    return (w==x && h==y) ||
           ((w==x || w==x/2) && (h==y/2 || h==((y/2+7)&~7u))) ||
           (w==x*2/5 && h==y*2/5);
}
constexpr unsigned step_targets(uint32_t w,uint32_t h) {
    unsigned mask=0;
    for (auto v:render_steps) {
        const uint32_t y=uint32_t(v), x=y/9*16;
        if (target_size(w,h,x,y)) mask|=step_bit(y);
    }
    for (auto x:auto_widths)
        if (target_size(w,h,x,(x*9/16+3)&~3u)) mask|=auto_level;
    return mask;
}

// 只认主场景的整幅、半高、半尺寸和 40% 后处理目标。输出交换链和
// 普通素材还需要按用途排除，不能单靠尺寸判定一张纹理可丢弃。
constexpr bool scene_target(uint32_t w,uint32_t h,bool native) {
    const uint32_t x=native?3840:2560, y=native?2160:1440;
    return (w==x && (h==y || h==y/2)) || (w==x/2 && h==y/2) ||
           (w==x*2/5 && h==y*2/5);
}
constexpr bool dedicated_target(uint32_t w,uint32_t h) {
    return w>1280 && h>720 && (scene_target(w,h,true) || step_targets(w,h));
}

// 只在跨档预检时调用。系统每次只返回区间中最大的连续空闲块。
// 分开统计互不重叠、足够容纳大型附件的区间，无法核实的部分一律不计。
struct ResizeRoom {
    uint64_t largest=0,usable=0;
    // 按 4K 附件大小向上取整，HDR 图需要至少一块能容纳 RGBA16F 的连续空间。
    static constexpr uint64_t block=33ull<<20, hdr=65ull<<20;
    template<class Query>
    static ResizeRoom read(int64_t end,uint64_t need,Query query) {
        struct Range { int64_t lo,hi; };
        Range todo[34]={{0,end}};
        ResizeRoom room;
        unsigned pending=1;
        for (unsigned i=0;pending && i<32 && room.usable<need;++i) {
            const auto [lo,hi]=todo[--pending];
            int64_t start=0;
            size_t bytes=0;
            if (hi<=lo || !query(lo,hi,start,bytes) ||
                start<lo || start>=hi || bytes>uint64_t(hi-start)) continue;
            if (!i) room.largest=bytes;
            if (bytes<block || room.largest<hdr) continue;
            room.usable+=bytes;
            if (uint64_t(start-lo)>=block) todo[pending++]={lo,start};
            const auto next=start+int64_t(bytes);
            if (uint64_t(hi-next)>=block) todo[pending++]={next,hi};
        }
        return room;
    }
};
}
