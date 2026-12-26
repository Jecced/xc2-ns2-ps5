// SPDX-License-Identifier: GPL-3.0-or-later
#define S9_PARSER_ONLY
#include "dump.cpp"
#include "module_bind.hpp"
#include "nx_unwind.hpp"
#include <cassert>
namespace eh=xc::compiler::unwind;
static void negative() {
    uint8_t data[10]={0x80,0x80,0x80,0x80,0x80,0x80,0x80,0x80,0x80,2};
    auto rejects=[](auto f) {
        try {f();} catch(const std::runtime_error&) {return true;}
        return false;
    };
    assert(rejects([&]{eh::Reader(data,0).leb();}));
    assert(rejects([&]{eh::Reader(data,0).take(UINT64_MAX);}));
    assert(rejects([&]{eh::Reader(data,7).fixed(4);}));
    assert(rejects([&]{eh::common(data,0);}));
    data[0]=0x7c;
    assert(eh::Reader(data,0).leb(true)==uint64_t(-4));
}
int main(int argc,char** argv) try {
    if(argc!=2) return 2;
    negative();
    for(unsigned i=0;i<std::size(xc::boot::profiles);i++) {
        const auto& spec=xc::boot::profiles[i];
        std::ifstream in(std::string(argv[1])+"/"+spec.name,std::ios::binary);
        Bytes bytes(std::istreambuf_iterator<char>{in},{});
        if(!xc::boot::compatible(i,bytes)) return 3;
        Nso image(bytes);
        auto records=eh::frames(image);
        size_t lsda=0;
        for(auto& f:records) {
            std::cout<<spec.name<<" "<<f.start<<" "<<f.end<<" "<<f.lsda<<" "<<f.program<<" "<<f.limit<<"\n";
            lsda+=f.lsda!=0;
        }
        std::cerr<<spec.name<<" frames="<<records.size()<<" lsda="<<lsda<<"\n";
    }
    return std::cout.flush()?0:4;
} catch(const std::exception& e) {
    std::cerr<<e.what()<<"\n";
    return 5;
}
