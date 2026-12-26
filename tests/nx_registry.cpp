// SPDX-License-Identifier: GPL-3.0-or-later
#define S9_PARSER_ONLY
#include "dump.cpp"
#include "lift_imm.h"
#include "ranges.hpp"
#include "nx_landing.hpp"
#include "nx_registry.hpp"
#include <cassert>
int main(int argc,char** argv) try {
    if(argc!=3) return 2;
    namespace eh=xc::compiler::unwind;
    using namespace xc::compiler::nx;
    const auto b=xc::boot::profiles[0].base;
    for(auto pad:{b-4,b+1,b+8}) {
        try {registry(0,12,{{0,8}},{{pad,b}});return 3;}
        catch(const std::invalid_argument&) {}
    }
    for(unsigned i=0;i<std::size(xc::boot::profiles);i++) {
        auto spec=xc::boot::profiles[i];
        std::ifstream in(std::string(argv[1])+"/"+spec.name,std::ios::binary);
        Bytes bytes(std::istreambuf_iterator<char>{in},{});
        if(!xc::boot::compatible(i,bytes)) return 4;
        Nso image(bytes);
        const auto ranges=xc::compiler::boundaries(image,i);
        eh::ExceptionTable exceptions(image,spec.base);
        eh::LandingPlan plan(image,spec.base,eh::native_slots(image,spec.base),exceptions.view());
        std::ofstream out(std::string(argv[2])+"/"+spec.name+".cpp",std::ios::binary);
        out<<registry(i,image.h.size[0],ranges,plan.owner);
        out.close();
        if(!out) return 5;
    }
} catch(const std::exception& e) {
    std::cerr<<e.what()<<"\n";
    return 6;
}
