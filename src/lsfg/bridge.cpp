// SPDX-License-Identifier: GPL-3.0-or-later
#include "bridge.h"

namespace swls {
static void check(VkResult result) {
    if (result != VK_SUCCESS) throw result;
}

Device::~Device() {
    if (queries) vkDestroyQueryPool(dev, queries, nullptr);
    if (pool) vkDestroyDescriptorPool(dev, pool, nullptr);
    for (auto v : pipelines) vkDestroyPipeline(dev, v, nullptr);
    for (auto v : playouts) vkDestroyPipelineLayout(dev, v, nullptr);
    for (auto v : layouts) vkDestroyDescriptorSetLayout(dev, v, nullptr);
    for (auto v : modules) vkDestroyShaderModule(dev, v.second, nullptr);
    for (auto v : samplers) vkDestroySampler(dev, v, nullptr);
    for (auto v : views) vkDestroyImageView(dev, v, nullptr);
    for (auto v : images) vkDestroyImage(dev, v, nullptr);
    for (auto v : buffers) vkDestroyBuffer(dev, v, nullptr);
    for (auto v : allocations) vkFreeMemory(dev, v, nullptr);
}

VkDeviceMemory Device::Allocate(VkMemoryRequirements req, VkMemoryPropertyFlags flags) {
    for (u32 i = 0; i < mem.memoryTypeCount; ++i) {
        if (!(req.memoryTypeBits & (1u << i)) || (mem.memoryTypes[i].propertyFlags & flags) != flags) continue;
        VkMemoryAllocateInfo ci{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr, req.size, i};
        VkDeviceMemory m{};
        check(vkAllocateMemory(dev, &ci, nullptr, &m));
        allocations.push_back(m);
        return m;
    }
    throw VK_ERROR_FEATURE_NOT_PRESENT;
}

vk::Image Device::CreateImage(const VkImageCreateInfo& ci) {
    VkImage image{};
    check(vkCreateImage(dev, &ci, nullptr, &image));
    images.push_back(image);
    VkMemoryRequirements req;
    vkGetImageMemoryRequirements(dev, image, &req);
    check(vkBindImageMemory(dev, image, Allocate(req, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT), 0));
    return {image};
}

vk::Buffer Device::CreateBuffer(const VkBufferCreateInfo& ci) {
    VkBuffer buffer{};
    check(vkCreateBuffer(dev, &ci, nullptr, &buffer));
    buffers.push_back(buffer);
    VkMemoryRequirements req;
    vkGetBufferMemoryRequirements(dev, buffer, &req);
    auto m = Allocate(req, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    check(vkBindBufferMemory(dev, buffer, m, 0));
    void* ptr{};
    check(vkMapMemory(dev, m, 0, ci.size, 0, &ptr));
    return {{buffer}, ptr};
}

vk::Sampler Device::CreateSampler(const VkSamplerCreateInfo& ci) {
    VkSampler sampler{};
    check(vkCreateSampler(dev, &ci, nullptr, &sampler));
    samplers.push_back(sampler);
    return {sampler};
}

vk::ImageView CreateWrappedImageView(Device& d, vk::Image image, VkFormat fmt) {
    VkImageViewCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, nullptr, 0, *image,
                             VK_IMAGE_VIEW_TYPE_2D, fmt, {}, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
    VkImageView view{};
    check(vkCreateImageView(d.dev, &ci, nullptr, &view));
    d.views.push_back(view);
    return {view};
}

vk::DescriptorPool CreateWrappedDescriptorPool(Device& d, u32 count, u32 sets,
                                               std::initializer_list<VkDescriptorType> types) {
    std::vector<VkDescriptorPoolSize> sizes;
    for (auto type : types) sizes.push_back({type, count});
    VkDescriptorPoolCreateInfo ci{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, nullptr, 0,
                                  sets, static_cast<u32>(sizes.size()), sizes.data()};
    check(vkCreateDescriptorPool(d.dev, &ci, nullptr, &d.pool));
    return {d.dev, d.pool};
}

vk::DescriptorSets CreateWrappedDescriptorSets(vk::DescriptorPool pool, std::span<const VkDescriptorSetLayout> layouts) {
    vk::DescriptorSets sets(layouts.size());
    VkDescriptorSetAllocateInfo ci{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, nullptr, pool.pool,
                                   static_cast<u32>(layouts.size()), layouts.data()};
    check(vkAllocateDescriptorSets(pool.device, &ci, sets.data()));
    return sets;
}

vk::DescriptorSetLayout CreateWrappedDescriptorSetLayout(Device& d, std::span<const VkDescriptorType> types,
                                                        VkShaderStageFlags stages) {
    std::vector<VkDescriptorSetLayoutBinding> bindings;
    for (auto type : types) bindings.push_back({static_cast<u32>(bindings.size()), type, 1, stages, nullptr});
    VkDescriptorSetLayoutCreateInfo ci{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, nullptr, 0,
                                       static_cast<u32>(bindings.size()), bindings.data()};
    VkDescriptorSetLayout layout{};
    check(vkCreateDescriptorSetLayout(d.dev, &ci, nullptr, &layout));
    d.layouts.push_back(layout);
    return {layout};
}

vk::PipelineLayout CreateWrappedPipelineLayout(Device& d, vk::DescriptorSetLayout set) {
    VkPipelineLayoutCreateInfo ci{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, nullptr, 0, 1, &set.value, 0, nullptr};
    VkPipelineLayout layout{};
    check(vkCreatePipelineLayout(d.dev, &ci, nullptr, &layout));
    d.playouts.push_back(layout);
    return {layout};
}

vk::Pipeline CreateWrappedComputePipeline(Device& d, vk::PipelineLayout layout, VkShaderModule module) {
    VkComputePipelineCreateInfo ci{};
    ci.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO;
    ci.stage = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0,
                VK_SHADER_STAGE_COMPUTE_BIT, module, "main", nullptr};
    ci.layout = *layout;
    VkPipeline pipeline{};
    check(vkCreateComputePipelines(d.dev, VK_NULL_HANDLE, 1, &ci, nullptr, &pipeline));
    d.pipelines.push_back(pipeline);
    return {pipeline};
}

// 只接受已验证的 Nightshade v3 Performance 缓存。忽略 32 字节头末端的对齐填充。
LsfgShaders::LsfgShaders(Device& d, std::span<const u32> words) : device(d) {
    if (words.size() != 327968 / 4 || words[0] != 0x4746534c || words[1] != 3 ||
        words[2] != 7521280 || words[3] || words[4] != 0xa29ee7e1 || words[5] != 0x288c98b5 ||
        words[6] != 25) throw VK_ERROR_INVALID_SHADER_NV;
    words = words.subspan(8);
    u32 crc = ~0u;
    for (auto x : words) {
        crc ^= x;
        for (int i = 0; i < 32; ++i) crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1u)));
    }
    if (~crc != 0x7250fd92u) throw VK_ERROR_INVALID_SHADER_NV;
    for (int i = 0; i < 25; ++i) {
        if (words.size() < 7) throw VK_ERROR_INVALID_SHADER_NV;
        const u32 id = words[0], count = words[1];
        words = words.subspan(2);
        if (count < 5 || count > words.size() || words[0] != 0x07230203 || d.modules.count(id))
            throw VK_ERROR_INVALID_SHADER_NV;
        VkShaderModuleCreateInfo ci{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, nullptr, 0,
                                    count * sizeof(u32), words.data()};
        VkShaderModule module{};
        check(vkCreateShaderModule(d.dev, &ci, nullptr, &module));
        d.modules.emplace(id, module);
        words = words.subspan(count);
    }
    if (!words.empty()) throw VK_ERROR_INVALID_SHADER_NV;
}
} // namespace swls
