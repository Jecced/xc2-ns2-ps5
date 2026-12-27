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
static void plan();
static void check_lead();
static void runs();
static void barrier();
static void costs();
static void jobs();
int main() { samples(); parts(); plan(); check_lead(); runs(); barrier(); costs(); jobs(); }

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

static void plan() {
    Window w{30,0,0,0,0,480000,450000,150000,1440};
    Sample s{11,120,1440};
    assert(cutAfter(w,s,0,2)==1250 && cutAfter(w,s,1,1)==2000);
    assert(!cutAfter(w,s,0,0) && !cutAfter(w,s,1600000,2));
    s.cuts=1;
    assert(cutAfter(w,s,0,2)==1666 && !cutAfter(w,s,0,1));
    s.draws=4550;
    assert(!cutAfter(w,s,0,2));
    s.draws=2000; w.gpu=240000;
    assert(!cutAfter(w,s,0,2));
    s.cuts=0;
    assert(cutAfter(w,s,0,2)==2000);
    ++s.extent; assert(!cutAfter(w,s,0,2));
}

static void check_lead() {
    Lead l;
    assert(!l.reserve(0,1,true) && !l.reserve(1,1,false) && !l.reserve(1,2,true));
    assert(l.reserve(1,1,true) && !l.reserve(1,1,true));
    assert(l.take() && !l.take() && l.reserve(1,1,true));
}

static void runs() {
    Repeat r; bool check=true;
    assert(!r.fast(false,check) && !check);
    for(int i=0;i<129;i++){
        assert(r.fast(true,check)==(i%64!=0));
        if(check) r.checked(i!=128);
    }
    assert(r.checks==3 && r.mismatch==1 && !r.fast(true,check) && !check);
}

static void barrier() {
    uint64_t data[]={11,22,30,40,39,50};
    assert(activeTicks(data,3)==31 && activeTicks(data,2)==21);
    assert(activeTicks(data,1)==11 && !activeTicks(data,4));
    data[3]=9; assert(!activeTicks(data,2));
    assert(scoped(true,4,true,false) && !scoped(true,5,true,false));
    assert(!scoped(true,1,false,false) && !scoped(true,1,true,true));
}

static void costs() {
    assert(down(35,0,0)==3 && down(36,8700,200)==0);
    assert(down(49,10500,100)==1 && down(51,18000,0)==2);
    assert(room(0,720,828) && !room(15000,720,828) && room(8000,720,828));
    Budget local;
    local.update(721,6000,1000);
    assert(!local.cost(721,1001));
    local.update((uint64_t(1280)<<32)|720,12222,0xfffffff0);
    assert(local.cost(720,5)==12222 && !local.cost(828,5) && !local.cost(720,1800));
    local.update((uint64_t(2560)<<32)|1440,80000,50);
    assert(local.cost(1440,51)==65535);
}

static void jobs() {
    assert(!defer(0,false,500,40) && !defer(1,true,500,40));
    assert(defer(1,false,500,40) && !defer(1,false,500,500));
    assert(!defer(2,false,0,500));
}
