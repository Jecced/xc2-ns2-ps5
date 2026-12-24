// SPDX-License-Identifier: GPL-3.0-or-later
#include "lift.hpp"
#include "module_bind.hpp"
#include <fstream>
#include <algorithm>
#include <cstdio>
#include <stdexcept>
int main(int argc,char** argv) {
    if(argc!=2 && argc!=3) return 2;
    unsigned failed=0;
    for(unsigned i:{3u,0u,1u,2u,4u,5u,6u}) {
        auto name=xc::boot::profiles[i].name;
        try {
            std::ifstream in(std::string(argv[1])+"/"+name,std::ios::binary);
            if(!in) throw std::runtime_error("missing input");
            std::vector<uint8_t> data(std::istreambuf_iterator<char>{in},{});
            if(argc==3) {
                auto entries=xc::compiler::entries(i,data);
                std::ifstream ref(std::string(argv[2])+"/"+name+"/funcs.h");
                if(!ref) throw std::runtime_error("missing reference");
                std::string line;
                size_t missing=0, matched=0;
                while(std::getline(ref,line)) {
                    auto p=line.find("void f_");
                    if(p==line.npos) continue;
                    auto addr=std::stoull(line.substr(p+7),nullptr,16);
                    if(std::binary_search(entries.begin(),entries.end(),addr)) ++matched;
                    else if(++missing<=10) std::fprintf(stderr,"missing %llx\n",addr);
                }
                std::fprintf(stderr,"%s matched=%zu missing=%zu unexpected=%zu\n",name,matched,missing,entries.size()-matched);
                failed+=!matched || missing || entries.size()!=matched;
                continue;
            }
            auto r=xc::compiler::lift(i,data,nullptr,nullptr);
            std::fprintf(stderr,"%s functions=%zu units=%zu traps=%zu\n",name,r.functions,r.units,r.traps);
            failed+=r.traps!=0;
        } catch(const std::exception& e) {
            std::fprintf(stderr,"%s: %s\n",name,e.what());
            ++failed;
        }
    }
    return failed?1:0;
}
