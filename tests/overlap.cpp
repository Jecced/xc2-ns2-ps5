// SPDX-License-Identifier: GPL-3.0-or-later
#include "../engine/overlap.hpp"
#include <cassert>
using namespace xc::flow;
static void samples() {
    Sample s{1,100,720,14000,5100};
    for (unsigned i=0;i<29;++i) {assert(!collect(s,8000));++s.serial;}
    s.extent=1440;
    for (unsigned i=0;i<30;++i) {assert(collect(s,16000)==(i==29));++s.serial;}
    assert(latest.first==30 && latest.last==59 && latest.gpu==480000);
    assert(!collect(s,0) && !history.n);
    assert(!collect(s,12000) && !collect(s,12000) && history.n==1);
    s.draws=12;
    assert(!collect(s,7000) && !history.n);
}
static void parts();
int main() { samples(); parts(); }

static void parts() {
    Parts<int> slots[72];
    int allocated=0;
    for (int i=0;i<7200;++i) {
        auto& p=slots[i%72]; p.reset();
        auto alloc=[&]{return ++allocated;};
        auto ok=[](int){return true;};
        assert(p.prepare(alloc,ok)); p.commit(-1);
        assert(p.prepare(alloc,ok)); p.commit(-2);
        assert(!p.prepare(alloc,ok));
    }
    assert(allocated==144);
    Parts<int> p;
    assert(!p.prepare([]{return 0;},[](int){return true;}));
    assert(!p.prepare([]{return 9;},[](int){return false;}));
    assert(p.used==0 && p.prepare([]{return 7;},[](int){return true;})==9);
}
