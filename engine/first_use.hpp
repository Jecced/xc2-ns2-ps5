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
// 超限直接回到整管线。为输入和输出两个绘制状态部件预留位置。
constexpr std::size_t part_limit=1024;
constexpr bool schedule_parts(std::size_t parts,std::size_t queued,std::size_t rasters) {
    return rasters<=3 && queued<=128 && queued+1+rasters<=128 &&
           parts<=part_limit-2 && parts+queued+1+rasters<=part_limit-2;
}
inline constexpr std::size_t key_batch=128;
}
