// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstddef>
#include <cstdint>

namespace xc::ps5 {
// 只认主场景的整幅、半高、半尺寸和 40% 后处理目标。输出交换链和
// 普通素材还需要按用途排除，不能单靠尺寸判定一张纹理可丢弃。
constexpr bool scene_target(uint32_t w,uint32_t h,bool native) {
    const uint32_t x=native?3840:2560, y=native?2160:1440;
    return (w==x && (h==y || h==y/2)) || (w==x/2 && h==y/2) ||
           (w==x*2/5 && h==y*2/5);
}

// 只在跨档预检时调用。系统每次只返回区间中最大的连续空闲块。
// 分开统计互不重叠、足够容纳大型附件的区间，无法核实的部分一律不计。
struct ResizeRoom {
    uint64_t largest=0,usable=0;
    // 常规附件池按 33 MiB 增长。HDR 图需要至少一块能容纳 RGBA16F 的连续空间。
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
