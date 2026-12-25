// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "spirv.hpp"
#include "preload.hpp"
#include "nvn_shaders.h"
#include <set>
namespace xc::compiler {
// 让游戏实际使用的反射器解析新程序。只接受有来源且槽位唯一的资源。
inline bool bind_program(const uint8_t* src,size_t size,const uint8_t* ctrl,
                         VulkanTrial& vk,nxrt::nvn::be::ShaderInfo& info,std::string& resources) {
    using namespace nxrt::nvn::be;
    if(!vk.error.empty() || vk.words.empty() || !src || !ctrl ||
       ctrl[4]!=201 || ctrl[5] || ctrl[6] || ctrl[7]) return false;
    auto control=read_control(ctrl);
    if(!control.valid || control.code_size!=size) return false;
    std::string error;
    if(!make_shader_info(src,ctrl,std::move(vk.words),vk.storage.empty()?nullptr:&vk.storage,
                         info,&error,nullptr) || !error.empty()) return false;
    std::set<std::pair<unsigned,unsigned>> slots;
    for(auto& d:info.refl.bindings)
        if(!slots.emplace(d.set,d.binding).second) return false;
    resources=describe_like_harness(info.refl);
    return resources.find("sb[?]")==std::string::npos;
}
}
