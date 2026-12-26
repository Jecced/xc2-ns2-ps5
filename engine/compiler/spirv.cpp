// SPDX-License-Identifier: GPL-3.0-or-later
// 从原包指令和控制段生成宿主 Vulkan 程序。
#include "spirv.hpp"
#include "nx_storage_order.hpp"
#include <shaderc/shaderc.h>
#include <cstring>
#include <cstdio>
#include <memory>
extern "C" {
#include "shader.h"
void xc_storage_begin(unsigned begin,unsigned end,unsigned first,unsigned carry);
unsigned xc_storage_word(unsigned slot);
void xc_branch_begin(const uint32_t* pairs,unsigned count);
}
namespace xc::compiler {
VulkanTrial vulkan(const Lowered& ir,std::span<const uint8_t> code) {
    VulkanTrial out;
    if(!ir.error.empty() || ir.instructions.empty() || code.size()<80 ||
       (ir.stage!=0 && ir.stage!=1 && ir.stage!=2 && ir.stage!=5)) {
        out.error="unsupported input or stage";
        return out;
    }
    if(ir.stage==2) {
        // 仅支持已核验的三角形输入、四顶点三角带输出布局。
        uint32_t sph[5];
        std::memcpy(sph,code.data(),sizeof sph);
        if(sph[0]!=0x100c1081 || sph[1] || sph[2]!=0x01000000 ||
           sph[3]!=0x07000000 || sph[4]!=4) {
            out.error="unknown geometry layout";return out;
        }
    }
    // 第一个指令组包含调度字及 NOP，保证 Eglantine 的相对分支偏移不变。
    const size_t head=ir.stage==5?0:16;
    constexpr uint64_t exitWord=0xe30000000007000full;
    std::vector<uint64_t> blob(head+2);
    if(head) std::memcpy(blob.data()+6,code.data(),80);
    blob.back()=0x50b0000000070f00ull;
    for(size_t i=0;i<ir.instructions.size()+4;++i) {
        if(!(blob.size()%4)) blob.push_back(0);
        auto word=i<ir.instructions.size()?ir.instructions[i]:exitWord;
        if(word>>52==0xe24 && ((word>>20)&0xffffff)==0xfffff8 && ((word>>16)&15)==7) word=exitWord;
        blob.push_back(word);
    }
    if(blob.size()-head>65536) {out.error="translation length limit";return out;}
    const auto* raw=reinterpret_cast<const uint8_t*>(blob.data());
    if(maxwell_binary_size(raw,blob.size()*8,ir.stage)!=blob.size()*8) {
        out.error="truncated instruction stream"; return out;
    }
    ShaderKey key{};
    key.glsl=1;
    key.vs_out_mask=~0u;
    if(ir.stage==5 && (ir.table_end<ir.table_begin || ir.shared_bytes>32768)) {
        out.error="compute layout bounds";return out;
    }
    key.shared_size=ir.shared_bytes?ir.shared_bytes:32768;
    xc_storage_begin(ir.table_begin,ir.table_end,
        ir.stage==0?first_vertex_storage(code,ir.table_begin,ir.table_end):0,
        ir.stage!=5 && storage_carry(code,ir.table_begin,ir.table_end));
    xc_branch_begin(ir.branches.data(),unsigned(ir.branches.size()/2));
    std::unique_ptr<ShaderInfo,decltype(&maxwell_free)> info(
        maxwell_translate(raw,blob.size()*8,ir.stage,&key),maxwell_free);
    if(!info || !info->msl || info->error[0]) {
        out.error=info && info->error[0]?info->error:"no GLSL";
        return out;
    }
    out.glsl=true;
    if(info->uses_gmem) {
        for(unsigned i=0;i<16;++i) {
            unsigned word=xc_storage_word(i);
            if(!word) break;
            char label[80];
            std::snprintf(label,sizeof label,"sb[c0+0x%x]=s1b%u",word,i+(ir.stage==5?0:16*ir.stage));
            if(i) out.storage+=' ';
            out.storage+=label;
        }
        if(out.storage.empty()) {out.error="unknown storage source";return out;}
    }
    const auto stage=ir.stage==5?shaderc_compute_shader:ir.stage==1?shaderc_fragment_shader:
                     ir.stage==2?shaderc_geometry_shader:shaderc_vertex_shader;
    static thread_local std::unique_ptr<shaderc_compiler,decltype(&shaderc_compiler_release)> compiler(
        shaderc_compiler_initialize(),shaderc_compiler_release);
    std::unique_ptr<shaderc_compile_options,decltype(&shaderc_compile_options_release)> opts(
        shaderc_compile_options_initialize(),shaderc_compile_options_release);
    if(!compiler || !opts) {out.error="shaderc init"; return out;}
    shaderc_compile_options_set_target_env(opts.get(),shaderc_target_env_vulkan,shaderc_env_version_vulkan_1_3);
    std::unique_ptr<shaderc_compilation_result,decltype(&shaderc_result_release)> result(
        shaderc_compile_into_spv(compiler.get(),info->msl,std::strlen(info->msl),stage,"trial","main",opts.get()),
        shaderc_result_release);
    if(!result || shaderc_result_get_compilation_status(result.get())!=shaderc_compilation_status_success) {
        out.error=result?shaderc_result_get_error_message(result.get()):"shaderc failed";
        return out;
    }
    const size_t n=shaderc_result_get_length(result.get());
    if(n%4 || n<20) {out.error="bad SPIR-V size";return out;}
    out.words.resize(n/4);
    std::memcpy(out.words.data(),shaderc_result_get_bytes(result.get()),n);
    if(out.words.front()!=0x07230203) {out.error="bad SPIR-V header";out.words.clear();}
    return out;
}
}
