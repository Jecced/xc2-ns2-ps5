// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <array>
#include <cstdint>

namespace xc::ps5 {
// 只统计本次启动首次请求的可记录图形键。已知整管线、驱动预测项和新发现项互斥。
// 由原预热锁串行化。绘制端只更新计数，存盘线程每两秒取走一组增量。
struct Coverage {
    struct Counts {
        uint64_t scene{};
        unsigned kind{},exact{},ready{},predicted{},missing{};
        unsigned total() const { return exact+predicted+missing; }
    };
    std::array<Counts,16> samples{};
    unsigned size{};
    void note(uint64_t scene,unsigned kind,bool exact,bool ready,bool predicted) {
        if(!size || samples[size-1].scene!=scene || samples[size-1].kind!=kind) {
            if(size<samples.size()) samples[size++]={scene,kind};
            else {samples.back().scene=0;samples.back().kind=3;}
        }
        auto& c=samples[size-1];
        if(exact) { ++c.exact; c.ready+=ready; }
        else if(predicted) ++c.predicted;
        else ++c.missing;
    }
    template<class Emit> void drain(Emit emit) {
        for(unsigned i=0;i<size;++i) emit(samples[i]);
        size=0;
    }
};
}
