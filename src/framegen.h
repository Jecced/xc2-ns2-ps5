// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <vulkan/vulkan.h>

extern "C" {
struct FgVk {
    VkPhysicalDevice phys;
    VkDevice dev;
    void (*wait_idle)();
};
extern FgVk xc_fg_vk;
struct FgBackend {
    bool (*ready)(uint32_t, uint32_t, uint32_t);
    void (*record)(VkCommandBuffer, uint32_t, VkImageView, VkImageView, VkImageView);
    bool (*gpu_ns)(uint32_t, uint64_t*);
};
extern const FgBackend xc_mihawk_backend;
}
