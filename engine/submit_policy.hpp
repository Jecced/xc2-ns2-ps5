// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <cstdint>

namespace xc::ps5 {
// 仅渲染线程修改。等候中的序号、队列耗尽、拆分命令和送显边界始终优先。
struct SubmitPolicy {
    bool automatic{};
    unsigned pressure{},frames{},calls{},records{},slow{},largest{},max_lock{},max_driver{};
    unsigned current_us{};
    bool first=true;
    static constexpr unsigned limit=4;

    bool dispatch(unsigned count,bool event,bool requested) const {
        return first || requested || count>=limit || (!event && !pressure);
    }
    void submitted(unsigned count,unsigned lock_us,unsigned driver_us) {
        first=false;
        ++calls;
        records+=count;
        largest=std::max(largest,count);
        max_lock=std::max(max_lock,lock_us);
        max_driver=std::max(max_driver,driver_us);
        // 正常帧约 80 微秒。突发拥堵时只合并已经在排队的工作，不等凑满批次。
        current_us+=std::min(driver_us,1000000u);
        if(current_us>=1000) pressure=9;
    }
    bool present() {
        first=true;
        if(current_us>=1000) ++slow;
        current_us=0;
        if(pressure) --pressure;
        return ++frames>=300 || (slow && frames>=60);
    }
    void reported() {
        calls=records=slow=largest=max_lock=max_driver=frames=0;
    }
};
}
