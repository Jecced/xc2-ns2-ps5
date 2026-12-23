// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "pacing.hpp"
#include <vulkan/vulkan.h>

namespace xc {
struct Image {
    VkImage image;
    VkImageView view;
    bool operator==(const Image&) const = default;
};
struct Target {
    VkPhysicalDevice gpu;
    VkDevice device;
    Image previous, next, output;
    bool lsfg_enabled; // 创建设备时已启用 FP16、无格式写、扩展存储格式、空描述符
    bool operator==(const Target&) const = default;
};

// 单设备、单送显线程。两张输入图按 current=0/1 交替更新，始终保留固定的图像和视图。
// 调用者保证相应槽的栅栏已完成、输入可读、输出可写和提交顺序，关闭时设备仍有效。
bool configure(const Target&, Settings, const char* external_file);
// 同一设备和尺寸下准备另一种算法。失败保留当前算法，切换前调用方须等当前提交完成。
bool switch_backend(Settings, const char* external_file);
// 在调用 configure 的线程上读取刚才的初始化诊断，不跨帧持有。
const char* generator_diagnostic();
bool retime(Settings);
using Reserve = bool (*)(void*);
bool record(VkCommandBuffer, unsigned slot, unsigned current, Sample, Reserve = nullptr, void* = nullptr);
bool finish(bool accepted, bool generated, uint64_t paired_wait_ns = 0);
bool gpu_time(unsigned slot, uint64_t& ns);
Counts stats();
void shutdown();
}
