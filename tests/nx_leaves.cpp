// SPDX-License-Identifier: GPL-3.0-or-later
// 私有模块只交给转换器和编译器，任何函数均不注册、不执行。
#include "clang.hpp"
#include "lift.hpp"
#include "module_bind.hpp"
#include <cstdio>
#include <fstream>
#include <iterator>
#include <stdexcept>
static void collect(void* user,const std::string&,const std::string& code) {
    auto& output=*static_cast<std::string*>(user);
    if(output.size()+code.size()>(32u<<20)) throw std::runtime_error("unit too large");
    output+=code;
}
int main(int argc,char** argv) try {
    const bool compare=argc==4 && std::string(argv[3])=="--compare";
    if(argc!=3 && !compare) return 2;
    std::ifstream in(argv[2],std::ios::binary);
    if(!in) return 3;
    std::string source(std::istreambuf_iterator<char>{in},{});
    const auto prefix=source.size();
    size_t accepted=0,examined=0;
    for(unsigned i=0;i<std::size(xc::boot::profiles);++i) {
        const auto name=xc::boot::profiles[i].name;
        std::ifstream stream(std::string(argv[1])+"/"+name,std::ios::binary);
        if(!stream) return 4;
        std::vector<uint8_t> bytes(std::istreambuf_iterator<char>{stream},{});
        auto stats=xc::compiler::integer_leaves(i,bytes,collect,&source);
        std::fprintf(stderr,"%s matched=%zu/%zu ops=%zu\n",name,stats.accepted,stats.examined,stats.operations);
        accepted+=stats.accepted;
        examined+=stats.examined;
    }
    if(!accepted || examined!=110631) return 5;
    if(compare) {
        std::fwrite(source.data()+prefix,1,source.size()-prefix,stdout);
        return std::fflush(stdout) || std::ferror(stdout)?9:0;
    }
    std::vector<char> object;
    std::string error;
    if(!xc::compiler::object_cpp20(source,object,error)) {
        std::fprintf(stderr,"%s\n",error.substr(0,1000).c_str());
        return 6;
    }
    std::fprintf(stderr,"functions=%zu source=%zu target=%zu\n",accepted,source.size()-prefix,object.size());
    // 仅将目标对象通过匿名管道交给 llvm-nm，不写可执行缓存。
    return std::fwrite(object.data(),1,object.size(),stdout)==object.size() && !std::fflush(stdout)?0:7;
} catch(const std::exception& e) {
    std::fprintf(stderr,"%s\n",e.what());
    return 8;
}
