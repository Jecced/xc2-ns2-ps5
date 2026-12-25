// SPDX-License-Identifier: GPL-3.0-or-later
// 用 XC2 本身的反射逻辑读回编译器的输出。这里不加载旧版的描述符表。
#include "spirv.hpp"
#include "nvn_shaders.h"
#include <spirv-tools/libspirv.hpp>
#include <array>
#include <cstdio>
#include <set>
namespace be=nxrt::nvn::be;
int main() {
    spvtools::SpirvTools validator(SPV_ENV_VULKAN_1_3);
    std::array<uint8_t,216> ctrl;
    std::vector<uint8_t> data;
    uint64_t id;
    uint32_t size;
    size_t errors=0,total=0;
    while(true) {
        auto n=std::fread(&id,1,8,stdin);
        if(!n && std::feof(stdin)) break;
        if(n!=8 || std::fread(&size,1,4,stdin)!=4 || !size || size>1048576 ||
           std::fread(ctrl.data(),1,216,stdin)!=216) return 2;
        data.resize(size);
        if(std::fread(data.data(),1,size,stdin)!=size) return 2;
        auto ir=xc::compiler::translate(data,ctrl);
        auto vk=xc::compiler::vulkan(ir,data);
        std::string error=vk.error;
        be::ShaderInfo info;
        if(ctrl[4]!=201 || ctrl[5] || ctrl[6] || ctrl[7]) return 3;
        auto control=be::read_control(ctrl.data());
        if(!control.valid || control.code_size!=size) return 3;
        if(error.empty() && !validator.Validate(vk.words)) error="validation";
        if(error.empty() && !be::make_shader_info(data.data(),ctrl.data(),std::move(vk.words),
                nullptr,info,&error,nullptr) && error.empty()) error="reflection";
        std::set<std::pair<unsigned,unsigned>> slots;
        for(auto& d:info.refl.bindings)
            if(!slots.emplace(d.set,d.binding).second) error="duplicate descriptor";
        if(!error.empty()) {
            if(++errors<=4) std::fprintf(stderr,"%s\n",error.substr(0,200).c_str());
        } else {
            auto text=be::describe_like_harness(info.refl);
            std::printf("%016llx\t%u\t%s\n",(unsigned long long)id,ir.stage,text.c_str());
        }
        ++total;
    }
    return !total || errors?1:0;
}
