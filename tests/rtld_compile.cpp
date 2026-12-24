// SPDX-License-Identifier: GPL-3.0-or-later
#include "unit.hpp"
#include <cstdio>
#include <fstream>
int main(int argc,char** argv) try {
    if(argc!=3) return 2;
    std::ifstream in(argv[1],std::ios::binary);
    if(!in) return 3;
    std::vector<uint8_t> module(std::istreambuf_iterator<char>{in},{});
    xc::compiler::Trial test;
    test.directory=argv[2];
    auto r=xc::compiler::lift(3,module,test.compile,&test);
    size_t size=0;
    for(auto& obj:test.objects) size+=obj.size();
    std::printf("rtld compile only: entries=%zu objects=%zu bytes=%zu traps=%zu hits=%zu\n",
                r.functions,test.objects.size(),size,r.traps,test.hits);
    return r.functions==46 && test.objects.size()==r.units && size?0:4;
} catch(const std::exception& e) {
    std::fprintf(stderr,"%s\n",e.what());
    return 5;
}
