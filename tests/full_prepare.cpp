// SPDX-License-Identifier: GPL-3.0-or-later
#include "../engine/full_prepare.hpp"
#include <cassert>
#include <sstream>
#include <iostream>
using namespace xc::ps5::full;
int main(int argc,char** argv) {
    xc::ps5::ScalarInputs candidates;
    candidates.read(0,0); candidates.read(1,0); candidates.read(0,2);
    candidates.read(15,4); candidates.read(15,0); candidates.read(16,0);
    assert(candidates.mask()==2);
    std::set<std::pair<unsigned,unsigned>> variants;
    auto add=[&](unsigned slots,unsigned sign) {
        assert(slots && !(sign&~slots));
        return variants.emplace(slots,sign).second;
    };
    assert(xc::ps5::vertex_variants(0x10000,add) && variants.empty());
    assert(xc::ps5::vertex_variants(2,add) && variants.size()==2);
    assert(variants.count({2,0}) && variants.count({2,2}));
    variants.clear();
    assert(xc::ps5::vertex_variants(0x12,add) && variants.size()==8);
    assert(variants.count({0x12,2}) && variants.count({0x12,0x10}));
    variants.clear();
    assert(xc::ps5::vertex_variants(0xffff,add) && variants.size()==32);
    unsigned calls=0;
    assert(!xc::ps5::vertex_variants(0x12,[&](auto,auto){++calls;return false;}) && calls==1);
    assert(!variant_schema(0) && variant_schema(1)!=1 && variant_schema(1)!=variant_schema(2));
    assert(fraction(0,true)==0 && fraction(singles,true)<.01 && fraction(jobs+1,true)==1);
    for(unsigned i=1;i<=jobs;++i) assert(fraction(i,true)>fraction(i-1,true));
    assert(fraction(0)==0 && fraction(singles)>.65 && fraction(jobs)==1 && fraction(jobs+1)==1);
    for(unsigned i=1;i<=jobs;++i) assert(fraction(i)>fraction(i-1));
    for(unsigned limit:{0u,1u,3u}) {
        Workers pool(limit);
        std::array<unsigned,jobs> hits{};
        unsigned rounds=0;
        for(unsigned base=0;base<jobs;base=batch_end(base)) {
            const unsigned end=batch_end(base);
            assert(end>base && end-base<=128 && (base>=singles || end<=singles));
            std::atomic<unsigned> next{base};
            std::atomic<unsigned> participants{};
            auto run=[&]() noexcept {
                ++participants;
                for(unsigned i=next++;i<end;i=next++) ++hits[i];
            };
            const auto width=base<singles?2u:4u;
            pool.run(run,width);
            assert(participants.load()==std::min(width,pool.size()));
            assert(hits[end-1]==1);
            ++rounds;
        }
        assert(rounds==91 && pool.size()<=limit+1);
        for(auto hit:hits) assert(hit==1);
        for(unsigned n=0;n<100;n++) {
            std::atomic<unsigned> callbacks{};
            auto job=[&]() noexcept { ++callbacks; };
            pool.run(job,n%5);
            assert(callbacks.load()==std::clamp(n%5,1u,pool.size()));
        }
    }
    std::string rows="hash\tresources\n0000000000000001\tx\n0000000000000002\ty\n0000000000000003\t\n0000000000000004\tz\n";
    auto valid=[&](std::string value,std::vector<Program> v) {
        std::istringstream input(value);
        return plan(input,v,2,4,1) && v.size()==3 && v.front().vs==4 && !v.front().fs;
    };
    std::vector<Program> pairs{{1,2,0},{1,3,0}};
    assert(valid(rows,pairs));
    assert(!valid(rows,{{1,2,0},{1,2,0}}));
    assert(!valid(rows,{{1,2,0},{1,3,5}}));
    assert(!valid(rows,{{1,2,0},{1,3,4}}));
    assert(!valid(rows,{{0,2,0},{1,3,0}}));
    assert(!valid(rows+"0000000000000001\t\n",pairs));
    assert(!valid(rows.substr(1),pairs));
    assert(!valid(rows.replace(rows.find("4\t"),1,"q"),pairs));
    std::istringstream a(std::string(168,'x')),b(std::string(168,'y')),c("short"),d(std::string(169,'x'));
    std::istringstream e(std::string(168,'x'));
    const auto code=schema(a,"A");
    assert(code && code!=schema(e,"B") && code!=schema(b,"A") && !schema(c,"A") && !schema(d,"A"));
    if(argc==2) {
        std::vector<Program> v;
        assert(read(argv[1],v) && v.size()==jobs);
        std::cout << "groups=" << groups << " unpaired=" << singles << " modules=" << modules << "\n";
    }
}
