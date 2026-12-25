// SPDX-License-Identifier: GPL-3.0-or-later
// 用 XC2 本身的反射逻辑读回编译器的输出。这里不加载旧版的描述符表。
#include "spirv.hpp"
#include "bindings.hpp"
#include "shader_jobs.hpp"
#include <cstdlib>
#include <spirv-tools/libspirv.hpp>
#include <array>
#include <cstdio>
namespace be=nxrt::nvn::be;
int main(int argc,char** argv) try {
    xc::compiler::Preload pack;
    if(argc>2 || (argc==2 && !pack.begin(argv[1]))) return 4;
    spvtools::SpirvTools validator(SPV_ENV_VULKAN_1_3);
    auto* choice=std::getenv("XC_SHADER_JOBS");
    if(choice && (choice[0]<'1' || choice[0]>'3' || choice[1])) return 7;
    xc::compiler::ShaderJobs jobs(choice?choice[0]-'0':1);
    size_t errors=0,total=0;
    bool eof=false;
    while(!eof || !jobs.empty()) {
        while(!eof && !jobs.full()) {
            xc::compiler::ShaderJob job{};
            uint32_t size;
            auto n=std::fread(&job.id,1,8,stdin);
            if(!n && std::feof(stdin) && !std::ferror(stdin)) {eof=true;break;}
            if(n!=8 || std::fread(&size,1,4,stdin)!=4 || !size || size>1048576 ||
               std::fread(job.control.data(),1,216,stdin)!=216) return 2;
            job.data.resize(size);
            if(std::fread(job.data.data(),1,size,stdin)!=size) return 2;
            jobs.submit(std::move(job));
        }
        if(jobs.empty()) break;
        auto [id,ctrl,data,stage,vk]=jobs.take();
        std::string error=vk.error;
        be::ShaderInfo info;
        std::string text;
        if(error.empty() && !validator.Validate(vk.words)) error="validation";
        if(error.empty() && !xc::compiler::bind_program(data.data(),data.size(),ctrl.data(),vk,info,text))
            error="reflection";
        if(!error.empty()) {
            if(++errors<=4) std::fprintf(stderr,"%s\n",error.substr(0,200).c_str());
        } else {
            if(argc==2 && !pack.add(id,info.spirv,text)) return 5;
            std::printf("%016llx\t%u\t%s\n",(unsigned long long)id,stage,text.c_str());
        }
        ++total;
    }
    if(!total || errors) return 1;
    return argc==2 && !pack.finish()?6:0;
} catch(const std::exception& e) {
    std::fprintf(stderr,"shader worker: %.180s\n",e.what());
    return 8;
}
