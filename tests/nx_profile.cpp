// SPDX-License-Identifier: GPL-3.0-or-later
// 单线程基准。分片限制每次提交给 Clang 的源码量，前一片对象在下一片编译前释放。
#include "clang.hpp"
#include "lift.hpp"
#include "module_bind.hpp"
#include <chrono>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>
using Clock=std::chrono::steady_clock;
static double seconds(Clock::time_point start) {return std::chrono::duration<double>(Clock::now()-start).count();}
struct Profile {
    std::string directory,header,source;
    size_t limit=0,units=0,hits=0,total=0;
    double compile=0;
    bool compare=false;
    void flush() {
        if(source.empty()) return;
        auto start=Clock::now();
        bool hit=false;
        std::string error;
        std::vector<char> object;
        auto path=directory+"/part-"+std::to_string(units)+".trial";
        if(!xc::compiler::cached_cpp20(path,header+source,object,error,hit))
            throw std::runtime_error("compile failed: "+error.substr(0,800));
        compile+=seconds(start);
        ++units;
        total+=object.size();
        hits+=hit;
        source.clear();
    }
    static void collect(void* user,const std::string&,const std::string& code) {
        auto& self=*static_cast<Profile*>(user);
        if(self.compare) {
            if(std::fwrite(code.data(),1,code.size(),stdout)!=code.size()) throw std::runtime_error("compare write");
            return;
        }
        if(!self.source.empty() && self.source.size()+code.size()>self.limit) self.flush();
        self.source+=code;
    }
};
int main(int argc,char** argv) try {
    if(argc!=5) return 2;
    auto start=Clock::now();
    Profile p;
    p.directory=argv[3];
    p.compare=std::string(argv[4])=="--compare";
    if(!p.compare) {
        std::ifstream in(argv[2],std::ios::binary);
        if(!in) return 3;
        p.header.assign(std::istreambuf_iterator<char>{in},{});
        p.limit=std::stoul(argv[4]);
        if(!p.limit || p.limit>16) return 4;
        p.limit<<=20;
    }
    size_t examined=0,converted=0,operations=0;
    for(unsigned i=0;i<std::size(xc::boot::profiles);i++) {
        const auto name=xc::boot::profiles[i].name;
        std::ifstream stream(std::string(argv[1])+"/"+name,std::ios::binary);
        if(!stream) return 5;
        std::vector<uint8_t> bytes(std::istreambuf_iterator<char>{stream},{});
        auto r=xc::compiler::native_units(i,bytes,p.collect,&p);
        std::fprintf(stderr,"%s candidates=%zu/%zu ops=%zu unsupported=%zu indirect=%zu end=%zu unresolved=%zu\n",
                     name,r.candidates,r.functions,r.operations,r.unknown,r.dispatch,r.fallthrough,r.unresolved);
        if(r.functions!=r.candidates+r.unknown+r.dispatch+r.fallthrough+r.unresolved) return 6;
        examined+=r.functions;
        converted+=r.candidates;
        operations+=r.operations;
    }
    p.flush();
    auto elapsed=seconds(start);
    std::fprintf(stderr,"functions=%zu/%zu instructions=%zu units=%zu hits=%zu bytes=%zu prepare=%.3f compiler_or_cache=%.3f total=%.3f\n",
                 converted,examined,operations,p.units,p.hits,p.total,elapsed-p.compile,p.compile,elapsed);
    return examined==110631 && converted>0 && !std::fflush(stdout)?0:7;
} catch(const std::exception& e) {
    std::fprintf(stderr,"%s\n",e.what());
    return 8;
}
