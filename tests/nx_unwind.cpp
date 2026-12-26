// SPDX-License-Identifier: GPL-3.0-or-later
#define S9_PARSER_ONLY
#include "dump.cpp"
#include "module_bind.hpp"
#include "nx_unwind.hpp"
#include "nx_cfi.hpp"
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
    assert(rejects([&]{eh::alignedOffset(uint64_t{1}<<62);}));
    assert(eh::alignedOffset(536870912)==INT32_MIN);
    data[0]=0x7c;
    assert(eh::Reader(data,0).leb(true)==uint64_t(-4));
    const uint8_t program[]={0x2d,0x44,0x2d,9,30,1};
    eh::Frame f{0,8,0,0,sizeof program,{true,false,0,0}};
    eh::Cfi rules;
    rules.append(program,0,f);
    assert(rules.rows.size()==2 && rules.flags[0].signedReturn && !rules.flags[1].signedReturn);
    assert(rules.moves.size()==1 && rules.moves[0].from==1 && rules.moves[0].to==30);
    const uint8_t bad[]={11};
    f.limit=1;
    assert(rejects([&]{eh::Cfi{}.append(bad,0,f);}));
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
        eh::Cfi cfi;
        for(auto& f:records) {
            std::cout<<spec.name<<" "<<f.start<<" "<<f.end<<" "<<f.lsda<<" "<<f.program<<" "<<f.limit<<"\n";
            auto first=cfi.rows.size();
            auto move=cfi.moves.size();
            cfi.append(image.image,spec.base,f);
            for(auto i=first;i<cfi.rows.size();i++) {
                auto& row=cfi.rows[i];
                std::cout<<row.pc<<" "<<unsigned(row.cfa_reg)<<" "<<row.cfa_off;
                for(unsigned j=0;j<row.nsaved;j++) {
                    auto& slot=cfi.saved[row.saved_first+j];
                    std::cout<<" "<<unsigned(slot.reg)<<" "<<slot.off;
                }
                while(move<cfi.moves.size() && cfi.moves[move].row==i)
                    std::cout<<" "<<unsigned(cfi.moves[move++].to)<<" reg";
                std::cout<<"\n";
            }
            lsda+=f.lsda!=0;
        }
        std::cerr<<spec.name<<" frames="<<records.size()<<" lsda="<<lsda<<" rows="<<cfi.rows.size()
                 <<" saved="<<cfi.saved.size()<<" moves="<<cfi.moves.size()<<"\n";
    }
    return std::cout.flush()?0:4;
} catch(const std::exception& e) {
    std::cerr<<e.what()<<"\n";
    return 5;
}
