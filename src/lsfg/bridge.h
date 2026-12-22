// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <map>
#include <span>
#include <vector>
#include <vulkan/vulkan.h>

namespace swls {
using u8 = uint8_t;
using u32 = uint32_t;
using u64 = uint64_t;
using f32 = float;

// Eden frame_gen/lossless_dll.h 中的 Performance 模块索引。
namespace PerformanceShader {
constexpr u32 MIPMAPS = 255, GENERATE = 256;
constexpr std::array<u32, 4> ALPHA{290, 291, 292, 293};
constexpr std::array<u32, 5> BETA{298, 299, 300, 301, 302};
constexpr std::array<u32, 5> GAMMA{280, 282, 283, 284, 285};
constexpr std::array<u32, 10> DELTA{280, 286, 287, 288, 289, 281, 294, 295, 296, 297};
}

struct Surface {
    VkImage image;
    VkImageView view;
    bool operator==(const Surface&) const = default;
};

// 句柄只作引用，Device 集中回收半途失败或切换时创建的资源。
namespace vk {
template<class T> struct Ref {
    T value{};
    T operator*() const { return value; }
};
using Image = Ref<VkImage>;
using ImageView = Ref<VkImageView>;
using Sampler = Ref<VkSampler>;
using DescriptorSetLayout = Ref<VkDescriptorSetLayout>;
using PipelineLayout = Ref<VkPipelineLayout>;
using Pipeline = Ref<VkPipeline>;
struct DescriptorPool { VkDevice device; VkDescriptorPool pool; };
using DescriptorSets = std::vector<VkDescriptorSet>;
struct Buffer : Ref<VkBuffer> { void* ptr; };
}

class Device {
public:
    VkDevice dev;
    std::array<Surface, 2> input;
    VkPhysicalDeviceMemoryProperties mem{};
    VkDescriptorPool pool{};
    std::vector<VkImage> images;
    std::vector<VkImageView> views;
    std::vector<VkBuffer> buffers;
    std::vector<VkDeviceMemory> allocations;
    std::vector<VkSampler> samplers;
    std::vector<VkDescriptorSetLayout> layouts;
    std::vector<VkPipelineLayout> playouts;
    std::vector<VkPipeline> pipelines;
    std::map<u32, VkShaderModule> modules;
    VkQueryPool queries{};

    Device(VkPhysicalDevice phys, VkDevice d, Surface a, Surface b) : dev{d}, input{a,b} {
        vkGetPhysicalDeviceMemoryProperties(phys, &mem);
    }
    Device(const Device&) = delete;
    Device& operator=(const Device&) = delete;
    ~Device();
    VkDeviceMemory Allocate(VkMemoryRequirements req, VkMemoryPropertyFlags flags);
    vk::Image CreateImage(const VkImageCreateInfo& ci);
    vk::Buffer CreateBuffer(const VkBufferCreateInfo& ci);
    vk::Sampler CreateSampler(const VkSamplerCreateInfo& ci);
};

using MemoryAllocator = Device;
class LsfgShaders {
    Device& device;
public:
    explicit LsfgShaders(Device& d, std::span<const u32> words);
    VkShaderModule Get(u32 id) const { return device.modules.at(id); }
};

vk::ImageView CreateWrappedImageView(Device&, vk::Image, VkFormat);
vk::DescriptorPool CreateWrappedDescriptorPool(Device&, u32, u32, std::initializer_list<VkDescriptorType>);
vk::DescriptorSets CreateWrappedDescriptorSets(vk::DescriptorPool, std::span<const VkDescriptorSetLayout>);
vk::DescriptorSetLayout CreateWrappedDescriptorSetLayout(Device&, std::span<const VkDescriptorType>, VkShaderStageFlags);
vk::PipelineLayout CreateWrappedPipelineLayout(Device&, vk::DescriptorSetLayout);
vk::Pipeline CreateWrappedComputePipeline(Device&, vk::PipelineLayout, VkShaderModule);
} // namespace swls
