// SPDX-License-Identifier: GPL-3.0-or-later
#include "unit.hpp"
#include "entry_table.hpp"
#include <cassert>
#include <cstdio>
#include <fstream>
int main(int argc,char** argv) try {
    if(argc!=3) return 2;
    std::ifstream in(argv[1],std::ios::binary);
    if(!in) return 3;
    std::vector<uint8_t> module(std::istreambuf_iterator<char>{in},{});
    xc::compiler::Trial test;
    unsigned index=3;
    const std::string option=argv[2];
    if(option.starts_with("--memory-only=")) {
        if(option.size()!=15 || option.back()<'0' || option.back()>'6') return 2;
        index=option.back()-'0';
    } else test.directory=option;
    auto expected=xc::compiler::entries(index,module);
    auto table=xc::compiler::entry_table(index,expected);
    if(test.directory.size()) {
        std::ofstream out(test.directory+"/entries.c");
        out<<"#include \"xc_cpu_decl.h\"\n#include <nxrecomp/ctx.h>\n"<<table;
        out.close();
        if(!out) return 6;
    }
    for(auto bad:{std::vector<uint64_t>{}, {0}, {3}, {4,4}, {8,4}}) {
        try {xc::compiler::entry_table(index,bad);return 7;}
        catch(const std::invalid_argument&) {}
    }
    auto r=xc::compiler::lift(index,module,test.compile,&test);
    size_t size=0;
    for(auto& obj:test.objects) size+=obj.size();
    std::printf("compile only: module=%u entries=%zu objects=%zu bytes=%zu traps=%zu hits=%zu\n",
                index,r.functions,test.objects.size(),size,r.traps,test.hits);
    return r.functions==expected.size() && test.objects.size()==r.units && size?0:4;
} catch(const std::exception& e) {
    std::fprintf(stderr,"%s\n",e.what());
    return 5;
}
