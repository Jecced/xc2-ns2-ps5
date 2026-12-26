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
// 仅独立版当次成功新建着色器目录时没有任何管线键。复用目录和个人版沿用小预算。
inline std::atomic<bool> new_shader_bundle{};
struct PartBudget {
    std::size_t parts,jobs,reserved;
    int workers;
};
constexpr PartBudget part_budget(bool fresh) {
    return fresh ? PartBudget{1024,128,128,2} : PartBudget{384,64,64,1};
}
inline PartBudget active_parts() {
    return part_budget(new_shader_bundle.load(std::memory_order_acquire));
}
// 超限回到整管线。为实际绘制的输入输出状态预留位置，预测任务不得占满。
constexpr bool schedule_parts(std::size_t parts,std::size_t queued,std::size_t rasters,PartBudget b) {
    if(rasters>3 || b.parts<b.reserved || parts>b.parts-b.reserved || queued>b.jobs) return false;
    const auto left=b.parts-b.reserved-parts;
    return queued<=left && 1+rasters<=left-queued && 1+rasters<=b.jobs-queued;
}
inline constexpr std::size_t key_batch=128;
}
