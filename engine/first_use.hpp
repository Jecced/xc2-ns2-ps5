// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <atomic>
#include <cstddef>
#include <cstdint>

namespace xc::ps5 {
// 设备初始化时发布，显式开启上游全量 GPL 时不接管其策略。
inline std::atomic<bool> fast_link{};
inline std::atomic<bool> first_use{};
constexpr bool use_parts(bool full,bool supported,bool fast,bool enabled) {
    return !full && supported && fast && enabled;
}
constexpr bool same_program(const uint64_t (&record)[3],const uint64_t (&program)[3]) {
    return program[0] && program[1] && record[0]==program[0] &&
           record[1]==program[1] && record[2]==program[2];
}
// 超限直接回到整管线。为绘制时才确定的输入输出状态预留 64 个位置。
constexpr std::size_t part_limit=384;
constexpr bool schedule_parts(std::size_t parts,std::size_t queued,std::size_t rasters) {
    return rasters<=3 && queued<=64 && queued+1+rasters<=64 &&
           parts<=part_limit-64 && parts+queued+1+rasters<=part_limit-64;
}
// 演出期间只提前准备少量尚未绑定的程序，给随后真正绑定的程序留出队列和缓存。
constexpr bool preview_parts(bool event,std::size_t unique,std::size_t bound,
                             std::size_t parts,std::size_t queued,std::size_t rasters) {
    return event && bound && unique>=bound && unique-bound<12 &&
           queued+1+rasters<=24 && schedule_parts(parts,queued,rasters);
}
constexpr bool link_room(std::size_t parts,std::size_t missing) {
    return missing<=4 && parts<=part_limit-missing;
}
// 保留线程正在编译的任务。只把尚未开始的同一组任务移到热队列，不增加任务总量。
template<class Queue,class Stages>
void promote(Queue& cold,Queue& hot,const Stages& stages) {
    for(auto it=cold.begin();it!=cold.end();) {
        if(it->st[0]==stages[0] && it->st[1]==stages[1] && it->st[2]==stages[2]) {
            hot.push_back(*it);
            it=cold.erase(it);
        } else ++it;
    }
}
inline constexpr std::size_t key_batch=128;
}
