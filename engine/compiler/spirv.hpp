// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "ampere.hpp"
namespace xc::compiler {
struct VulkanTrial {
    std::string error;
    std::vector<uint32_t> words;
    bool glsl=false;
    std::string storage;
};
VulkanTrial vulkan(const Lowered& ir,std::span<const uint8_t> code);
}
