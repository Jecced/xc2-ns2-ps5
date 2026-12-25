// SPDX-License-Identifier: GPL-3.0-or-later
#include "ampere.hpp"
#include <cstring>
#include "lower_to_maxwell.h"

namespace xc::compiler {
// 与 NVN2 控制段一致。仅做指令转换，尚未生成资源描述和 Vulkan 程序。
Lowered translate(std::span<const uint8_t> code,std::span<const uint8_t> control) {
    Lowered out;
    if(control.size()<0x58 || code.size()>(1u<<20)) {
        out.error="invalid bounds"; return out;
    }
    out.stage=control[0x56]|unsigned(control[0x57])<<8;
    uint32_t end;
    std::memcpy(&end,&control[0x38],4);
    unsigned start=out.stage==5?0:128;
    if(out.stage>5 || end>code.size() || end<=start || end%16) {
        out.error="invalid extent"; return out;
    }
    while(end>start && std::all_of(code.begin()+end-16,code.begin()+end,[](uint8_t b){return b==0;})) end-=16;
    if(end==start) {out.error="empty program";return out;}
    std::vector<Shader::Ampere::Instruction> input((end-start)/16);
    std::memcpy(input.data(),code.data()+start,end-start);
    auto result=Shader::Ampere::LowerToMaxwell(input,"xc-packed");
    if(!result || result.instructions.empty()) {
        out.at=result.error_offset;
        out.error=result.error.empty()?"no output":std::string(result.error);
        return out;
    }
    out.texture=result.required_texture_buffer;
    out.instructions=std::move(result.instructions);
    out.offsets=std::move(result.source_instruction_offsets);
    return out;
}
}
