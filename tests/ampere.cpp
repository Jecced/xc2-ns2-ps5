// SPDX-License-Identifier: GPL-3.0-or-later
#include "ampere.hpp"
#ifdef XC_VULKAN_TRIAL
#include "spirv.hpp"
#include <spirv-tools/libspirv.hpp>
#endif
#include <array>
#include <map>
#include <cstdio>
#include <cassert>
#include <algorithm>
int main() {
    std::array<uint8_t,216> ctrl{};
    std::vector<uint8_t> data(256);
    using xc::compiler::translate;
    assert(!translate(data,{}).error.empty());
    ctrl[0x56]=5; ctrl[0x38]=16;
    assert(!translate(data,ctrl).error.empty());
    ctrl[0x39]=2;
    assert(!translate(data,ctrl).error.empty());
    std::map<std::string,size_t> errors;
    size_t total=0,passed=0,words=0,networks=0,products=0;
#ifdef XC_VULKAN_TRIAL
    size_t glsl=0,spirv=0;
    spvtools::SpirvTools validator(SPV_ENV_VULKAN_1_3);
#endif
    uint64_t id;
    uint32_t size;
    while(true) {
        auto n=std::fread(&id,1,8,stdin);
        if(n==0 && std::feof(stdin)) break;
        if(n!=8 || std::fread(&size,1,4,stdin)!=4 || !size || size>1048576 ||
           std::fread(ctrl.data(),1,216,stdin)!=216) return 2;
        data.resize(size);
        if(std::fread(data.data(),1,size,stdin)!=size) return 2;
        auto out=translate(data,ctrl);
        if(out.error.empty()) {
            if(out.stage==5) {
                size_t source=0,packed=0;
                for(size_t i=0;i<out.offsets.size() && i<data.size()/16;++i)
                    source+=data[i*16]==0x3c && (data[i*16+1]&15)==2;
                for(auto word:out.instructions) packed+=word>>48==0xfc91;
                if(source!=packed) return 3;
                networks+=source!=0;
                products+=packed;
            }
            ++passed;
            words+=out.instructions.size();
#ifdef XC_VULKAN_TRIAL
            auto vk=xc::compiler::vulkan(out,data);
            glsl+=vk.glsl;
            if(vk.words.empty()) ++errors[vk.error.substr(0,24)];
            else if(!validator.Validate(vk.words)) ++errors["validation"];
            else ++spirv;
#endif
        }
        else {
            const size_t pos=(out.stage==5?0:128)+out.at;
            char label[32]{};
            if(pos+16<=size)
                std::snprintf(label,sizeof label," stage%u op%03x",out.stage,data[pos]+((data[pos+1]&15)<<8));
            ++errors[out.error+label];
        }
        ++total;
    }
    std::vector<std::pair<size_t,std::string>> ranked;
    for(auto& [key,count]:errors) ranked.emplace_back(count,key);
    std::sort(ranked.rbegin(),ranked.rend());
    std::printf("input=%zu lowered=%zu rejected=%zu words=%zu\n",total,passed,total-passed,words);
    for(auto& [n,reason]:ranked) std::printf("%zu %s\n",n,reason.c_str());
#ifdef XC_VULKAN_TRIAL
    std::printf("glsl=%zu validated=%zu\n",glsl,spirv);
    if(spirv!=total) return 1;
#endif
    std::printf("matrix programs=%zu products=%zu\n",networks,products);
    return total!=12137 || passed!=total || networks!=20 || products!=5376;
}
