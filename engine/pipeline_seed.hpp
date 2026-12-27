// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iterator>

namespace xc::ps5::seed {
// 只描述可复用的绘制状态。顶点和目标格式使用 Vulkan 枚举值，不保存指针或驱动数据。
struct Attribute {
    uint8_t location, binding;
    uint16_t offset;
    uint32_t format;
};
struct State {
    uint32_t color[8], count, depth, stencil, samples, attributes;
    Attribute attr[16];
    uint8_t instance[16];
    uint8_t blend[8][8]; // 开关、颜色和透明度的四个因子、两种运算、写掩码
    uint8_t raster[13];  // 从逻辑运算开关到 SDR 映射
    uint8_t padding[7];
};
struct Recipe {
    uint64_t stages[3], samplers;
    uint32_t state;
};
static_assert(sizeof(State)==280 && sizeof(Attribute)==8 && offsetof(State,raster)==260);

#include "pipeline_recipes.inc"

// 与上游文件读取边界一致。实际并行度和常驻数量由编译队列控制。
inline constexpr size_t limit=400000;
static_assert(std::size(recipes)<=limit && std::size(states)<=std::size(recipes));

// 先载入玩家已有的记录，补入清单缺项。新增的内置项不回写到个人文件，
// 以后首次绘制的其他组合仍由原保存线程独立追加。不因旧清单超过 1024 而跳过剩余内置记录。
template<class Record,class Records,class Seen,class Index,class Digest>
size_t merge(Records& records,Seen& seen,Index& index,Digest digest) {
    const auto old=records.size();
    for(const auto& item:recipes) {
        if(records.size()>=limit) break;
        if(!item.stages[0] || item.state>=std::size(states)) continue;
        Record r{};
        static_assert(sizeof r.rest==sizeof(State) && sizeof r.h==sizeof item.stages);
        std::memcpy(r.h,item.stages,sizeof r.h);
        r.uint_samplers=item.samplers;
        std::memcpy(r.rest,&states[item.state],sizeof r.rest);
        if(!seen.insert(digest(r)).second) continue;
        for(auto h:r.h) if(h) index.emplace(h,records.size());
        records.push_back(r);
    }
    return records.size()-old;
}
}
