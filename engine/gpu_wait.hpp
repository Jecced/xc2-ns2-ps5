// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <atomic>
#include <cstdint>

namespace xc::ps5 {
// 只改变无限期等待的前段。查询出错立即交回调用者，超出轮询预算后仍等原信号。
template<class Result,class Wait,class Pause>
Result wait_timeline(bool enabled,uint64_t timeout,int age,bool flushed,
                     Result expired,Wait wait,Pause pause) {
    if (enabled && timeout==UINT64_MAX && age==2 && flushed) {
        for(unsigned i=0;i<64;++i) {
            const auto result=wait(uint64_t{0});
            if(result!=expired) return result;
            pause();
        }
    }
    return wait(timeout);
}

// 较早发出的查询可能较晚返回，不能把其他线程已确认的进度写回旧值。
inline uint64_t publish_completed(std::atomic<uint64_t>& done,uint64_t checked) {
    auto old=done.load();
    while (old<checked && !done.compare_exchange_weak(old,checked)) {}
    return old<checked ? checked : old;
}

struct GuestSlot {
    const void* window=nullptr;
    int index=-1;
    uint64_t wait_us=0;
};
inline thread_local GuestSlot pending_slot{}, rendering_slot{};
// 跨线程或错序时宁可标记缺失，不用上一帧的等待补齐。
inline GuestSlot consume_slot(const void* w,int i) {
    const auto sample=pending_slot;
    pending_slot={};
    return w && sample.window==w && sample.index==i ? sample : GuestSlot{};
}
struct RenderSlotScope {
    GuestSlot previous=rendering_slot;
    explicit RenderSlotScope(GuestSlot sample) { rendering_slot=sample; }
    ~RenderSlotScope() { rendering_slot=previous; }
};
}
