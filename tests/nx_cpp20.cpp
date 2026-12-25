// SPDX-License-Identifier: GPL-3.0-or-later
// 用内置编译器和真实的 nxrecomp 类型编译合成用例，不加载目标程序。
#include "clang.hpp"
#include <cstdio>
#include <fstream>
#include <iterator>
int main(int argc,char** argv) {
    if(argc!=4) return 2;
    std::string source;
    for(int i=1;i<=2;++i) {
        std::ifstream file(argv[i],std::ios::binary);
        if(!file) return 2;
        source.append(std::istreambuf_iterator<char>(file),{});
        source+='\n';
    }
    std::string diagnostics;
    std::vector<char> obj;
    bool hit=false;
    auto file=std::string(argv[3])+".cache";
    if(!xc::compiler::cached_cpp20(file,source,obj,diagnostics,hit) || hit) {
        std::fprintf(stderr,"%s\n",diagnostics.substr(0,1600).c_str());
        return 3;
    }
    std::vector<char> again;
    if(!xc::compiler::cached_cpp20(file,source,again,diagnostics,hit) || !hit || obj!=again) return 4;
    std::ofstream out(argv[3],std::ios::binary);
    out.write(obj.data(),obj.size());
    out.close();
    if(!out) return 5;
    std::printf("PS5 object %zu bytes, cache verified\n",obj.size());
}
