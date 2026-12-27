// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <vulkan/vulkan.h>

namespace xc::ps5 {
// 超分和送显都由渲染线程串行录制。每次送显开始就消费，暂停和跳过同样清空。
struct FrameGuide {
    bool wanted{};
    VkImageView next{};
    VkImageView take() {
        auto result=next;
        next=VK_NULL_HANDLE;
        wanted=false;
        return result;
    }
};
inline thread_local FrameGuide frame_guide;
}
