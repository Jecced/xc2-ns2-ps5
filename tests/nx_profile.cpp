// SPDX-License-Identifier: GPL-3.0-or-later
// 分片限制每次提交给 Clang 的源码量。多线程时记录主线程等待的总时间。
#include "clang.hpp"
#include "nx_partition.hpp"
#include <memory>
#include "lift.hpp"
#include "module_bind.hpp"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include "xc_sites.hpp"
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>
using Clock=std::chrono::steady_clock;
static double seconds(Clock::time_point start) {return std::chrono::duration<double>(Clock::now()-start).count();}
struct Profile {
    std::string directory,header;
    size_t limit=0;
    std::unique_ptr<xc::compiler::NativeJobs> jobs;
    std::unique_ptr<xc::compiler::NativePartition> parts;
    bool compare=false;
    static void collect(void* user,const std::string& name,const std::string& code) {
        auto& self=*static_cast<Profile*>(user);
        if(self.compare) {
            if(std::fwrite(code.data(),1,code.size(),stdout)!=code.size()) throw std::runtime_error("compare write");
            return;
        }
        uint64_t address=0;
        if(!name.starts_with("f_")) throw std::runtime_error("invalid entry prefix");
        auto [end,error]=std::from_chars(name.data()+2,name.data()+name.size(),address,16);
        if(error!=std::errc{} || end!=name.data()+name.size()) throw std::runtime_error("invalid entry address");
        self.parts->append(address,code);
    }
};
int main(int argc,char** argv) try {
    if(argc!=5 && argc!=6) return 2;
    auto start=Clock::now();
    Profile p;
    p.directory=argv[3];
    p.compare=std::string(argv[4])=="--compare";
    unsigned workers=argc==6?std::stoul(argv[5]):1;
    if(!p.compare) {
        std::ifstream in(argv[2],std::ios::binary);
        if(!in) return 3;
        p.header.assign(std::istreambuf_iterator<char>{in},{});
        p.limit=std::stoul(argv[4]);
        if(!p.limit || p.limit>16) return 4;
        p.limit<<=20;
    }
    p.jobs=std::make_unique<xc::compiler::NativeJobs>(p.directory,std::move(p.header),workers);
    if(!p.compare) {
        std::vector<uint64_t> prior;
        if(auto file=std::getenv("XC_PRIOR_ENTRIES")) {
            std::ifstream input(file);
            uint64_t address;
            while(input>>std::hex>>address) {
                if(!address || (address&3) || prior.size()>=7*65536) return 9;
                prior.push_back(address);
            }
            if(!input.eof() || prior.empty()) return 9;
        }
        p.parts=std::make_unique<xc::compiler::NativePartition>(*p.jobs,p.limit,std::move(prior));
    }
    size_t examined=0,converted=0,operations=0;
    for(unsigned i=0;i<std::size(xc::boot::profiles);i++) {
        const auto name=xc::boot::profiles[i].name;
        std::ifstream stream(std::string(argv[1])+"/"+name,std::ios::binary);
        if(!stream) return 5;
        std::vector<uint8_t> bytes(std::istreambuf_iterator<char>{stream},{});
        auto r=xc::compiler::native_units(i,bytes,p.collect,&p,xc::compiler::embedded_sites(i));
        std::fprintf(stderr,"%s candidates=%zu/%zu ops=%zu unsupported=%zu indirect=%zu end=%zu unresolved=%zu stubs=%zu guarded=%zu\n",
                     name,r.candidates,r.functions,r.operations,r.unknown,r.dispatch,r.fallthrough,r.unresolved,r.stubs,r.guarded);
        if(r.functions!=r.candidates+r.unknown+r.dispatch+r.fallthrough+r.unresolved) return 6;
        examined+=r.functions;
        converted+=r.candidates;
        operations+=r.operations;
    }
    if(p.parts) {
        p.parts->finish();
        std::fprintf(stderr,"added=%zu\n",p.parts->added);
    }
    auto elapsed=seconds(start);
    auto& j=*p.jobs;
    std::fprintf(stderr,"functions=%zu/%zu instructions=%zu units=%zu hits=%zu bytes=%zu workers=%u prepare=%.3f blocked=%.3f total=%.3f\n",
                 converted,examined,operations,j.units,j.hits,j.bytes,workers,elapsed-j.blocked,j.blocked,elapsed);
    return examined==110631 && converted>0 && !std::fflush(stdout)?0:7;
} catch(const std::exception& e) {
    std::fprintf(stderr,"%s\n",e.what());
    return 8;
}
