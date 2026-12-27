// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>

namespace xc::sky {
// 只标记本帧由原生高亮提取实际读取的场景色。生命周期跟随 GPU 图像，
// 不缓存 Texture 指针，不按某次启动的纹理编号或固定分辨率匹配。
struct SceneLoad {
    uint64_t frame{};
    bool seen{};
    void extracted(uint64_t present) {frame=present;seen=true;}
    // 同帧的光照叠加、提交拆分和后处理必须保留已有内容。新帧若先发生
    // 拷贝、存储写入或显式纹理清除，就不能再把那次写入当成旧画面。
    void written(uint64_t present) {
        if(seen && present!=frame) seen=false;
    }
    bool first_attachment(uint64_t present,bool gpu_current) {
        if(!seen || frame==present) return false;
        seen=false;
        return gpu_current && present==frame+1;
    }
};

inline bool can_restore(bool first,bool load,bool packed,bool ordinary,
                         uint32_t width,uint32_t height,uint32_t area_w,uint32_t area_h) {
    return first && load && packed && ordinary && width && height &&
           width==area_w && height==area_h;
}

// 只允许紧邻的真实帧消费一次，不让转场或尺寸变化复用旧画面。
struct CleanFrame {
    uint64_t frame{},scene{};
    uint32_t width{},height{};
    bool ready{};
    void saved(uint64_t f,uint64_t epoch,uint32_t w,uint32_t h) {
        *this={f,epoch,w,h,true};
    }
    bool consume(uint64_t f,uint64_t epoch,uint32_t w,uint32_t h) {
        if(!ready || f==frame) return false;
        ready=false;
        return f>frame && f-frame==1 && scene==epoch && width==w && height==h;
    }
};
}
