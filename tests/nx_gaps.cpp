// SPDX-License-Identifier: GPL-3.0-or-later
// 把静态转换缺口与已编译目标的未定义引用关联。只输出分类计数，不输出模块地址或源码。
#define S9_PARSER_ONLY
#include "dump.cpp"
#include "lift_imm.h"
#include "ranges.hpp"
#include "module_bind.hpp"
#include "nx_decode.hpp"
#include <capstone/capstone.h>
#include <array>
namespace nx=xc::compiler::nx;
struct Classification {
    csh cs=0;
    std::map<uint32_t,unsigned> groups;
    Classification() {
        require(cs_open(CS_ARCH_ARM64,CS_MODE_ARM,&cs)==CS_ERR_OK,"capstone open");
        if(cs_option(cs,CS_OPT_DETAIL,CS_OPT_ON)!=CS_ERR_OK) {
            cs_close(&cs);
            throw std::runtime_error("capstone detail");
        }
    }
    ~Classification() {cs_close(&cs);}
    Classification(const Classification&)=delete;
    Classification& operator=(const Classification&)=delete;
    unsigned family(uint32_t w) {
        auto [it,inserted]=groups.try_emplace(w,0);
        if(!inserted) return it->second;
        cs_insn* ins=nullptr;
        if(cs_disasm(cs,reinterpret_cast<const uint8_t*>(&w),4,0,1,&ins)) {
            const bool auth=cs_insn_group(cs,ins,ARM64_GRP_PAC);
            cs_free(ins,1);
            if(auth) return it->second=16;
        }
        return it->second=major(w);
    }
private:
    static unsigned major(uint32_t w) {
        auto group=(w>>25)&15;
        if(group==7 || group==15) return 1;
        if(group==10 || group==11) return 2;
        if(group==13) return 4;
        return 8;
    }
};
int main(int argc,char** argv) try {
    if(argc!=2) return 2;
    std::set<U> compiled,missing;
    U address;
    char kind;
    while(std::cin>>kind>>std::hex>>address) {
        if(kind!='T' && kind!='U') return 3;
        if(!(kind=='T'?compiled:missing).insert(address).second) return 4;
    }
    if(!std::cin.eof() || compiled.empty()) return 5;
    Classification classify;
    std::array<size_t,32> all{},direct{};
    for(unsigned i=0;i<std::size(xc::boot::profiles);i++) {
        auto& spec=xc::boot::profiles[i];
        std::ifstream in(std::string(argv[1])+"/"+spec.name,std::ios::binary);
        Bytes bytes(std::istreambuf_iterator<char>{in},{});
        if(!xc::boot::compatible(i,bytes)) return 6;
        Nso image(bytes);
        const auto base=spec.base;
        auto rows=xc::compiler::boundaries(image,i);
        size_t used=0,absent=0;
        for(auto [start,end]:rows) {
            if(compiled.erase(base+start)) continue;
            unsigned mask=0;
            for(U pos=start;pos<end;pos+=4) {
                auto w=image.u32(pos);
                nx::Flow flow{base+start,base+end};
                if(nx::decode(w,base+pos,flow).empty()) mask|=classify.family(w);
            }
            ++all[mask];
            ++absent;
            if(missing.erase(base+start)) {
                ++used;
                ++direct[mask];
            }
        }
        std::cout<<spec.name<<" absent="<<absent<<" direct="<<used<<"\n";
    }
    if(!compiled.empty() || !missing.empty()) return 7;
    for(unsigned mask=0;mask<all.size();mask++) if(all[mask]) {
        std::cout<<"group";
        if(!mask) std::cout<<"-boundary";
        if(mask&1) std::cout<<"-fp/simd";
        if(mask&2) std::cout<<"-branch/system";
        if(mask&4) std::cout<<"-register";
        if(mask&8) std::cout<<"-other";
        if(mask&16) std::cout<<"-pointer-auth";
        std::cout<<" absent="<<all[mask]<<" direct="<<direct[mask]<<"\n";
    }
} catch(const std::exception& e) {
    std::cerr<<e.what()<<"\n";
    return 8;
}
