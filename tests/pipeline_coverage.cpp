// SPDX-License-Identifier: GPL-3.0-or-later
#include "../engine/pipeline_coverage.hpp"
#include <cassert>
int main() {
    xc::ps5::Coverage stats;
    stats.note(1,0,true,true,true);
    stats.note(1,0,true,false,false);
    stats.note(1,0,false,false,true);
    stats.note(1,0,false,false,false);
    auto s=stats.samples.front();
    assert(s.total()==4 && s.ready==1 && s.exact==2 && s.predicted==1 && s.missing==1);
    for(unsigned i=2;i<=50;++i) stats.note(i,2,false,false,false);
    unsigned total=0;
    assert(stats.size==16 && stats.samples.back().kind==3);
    stats.drain([&](auto c){total+=c.total();});
    assert(total==53 && !stats.size);
    stats.note(51,1,false,false,true);
    assert(stats.samples.front().total()==1);
}
