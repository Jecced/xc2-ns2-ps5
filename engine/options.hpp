// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <xc/runtime.hpp>
#include "scene.hpp"
#include <vulkan/vulkan.h>

namespace xc::ps5 {
// 菜单和送显运行在同一渲染线程。设备特性在 vkCreateDevice 成功后一次写入。
inline bool lsfg_enabled{};
inline bool repeat{};
inline VkImage scene{};
inline VkExtent2D scene_extent{};
inline VkCommandBuffer scene_cmd{};
inline int method{};
inline bool adaptive=true, low_latency=true;
inline const char* status="关闭";
inline FrameTimes timing;
inline double real_fps{},gen_fps{},out_fps{};
inline bool accepted(VkResult r) { return r==VK_SUCCESS || r==VK_SUBOPTIMAL_KHR; }
}
