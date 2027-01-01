// SPDX-License-Identifier: GPL-3.0-or-later
#include "../engine/overlap.hpp"
#include "../engine/frame_threads.hpp"
#include "../engine/gpu_wait.hpp"
#include "../engine/ring_ranges.hpp"
#include <cassert>
using namespace xc::flow;
static void samples() {
    SplitCost cost;
    uint64_t stamps[]{100,200,350,340,500,500};
    cost.boundaries(stamps,3,2.5);
    assert(cost.gap==250 && cost.overlap==25 && cost.edges==3 && cost.measured==1);
    SplitCost invalid;
    uint64_t wrap[]{UINT64_MAX,4};
    invalid.boundaries(wrap,1,1);
    invalid.boundaries(stamps,17,1);
    assert(!invalid.measured);
    for (unsigned i=0;i<64;++i)
        assert(keepWrites(i&1,i&2,i&4,i&8,i&16,i&32)==(i==15));
    Sample s{1,100,720,14000,5100};
    for (unsigned i=0;i<29;++i) {assert(!collect(s,8000));++s.serial;}
    s.extent=1440;
    for (unsigned i=0;i<30;++i) {assert(collect(s,16000)==(i==29));++s.serial;}
    assert(latest.first==30 && latest.last==59 && latest.gpu==480000);
    assert(!collect(s,0) && !history.n);
    assert(!collect(s,12000) && !collect(s,12000) && history.n==1);
    s.draws=12;
    assert(!collect(s,7000) && !history.n);
    cost.tail(2,1024,999999);
    cost.tail(1,512,1000000);
    s.draws=4000; s.cost=cost;
    assert(!collect(s,7000));
    ++s.serial; ++s.policy.phase;
    assert(!collect(s,7000) && history.n==1 && history.cost.gap==250);
    assert(history.cost.slow==1 && history.cost.records==3 && history.cost.batches==2);
    assert(history.cost.tailWait==1536 && history.cost.tailSubmit==1999999);
}
static void adaptive() {
    Window w{30,0,0,0,0,450000,420000,120000,1440,1,30};
    Planner p;
    Sample s{31,2000,1440,14000,128};
    p.observe(w,1000);
    assert(p.ready(s,2000) && !p.ready(s,1501000));
    assert(!p.decide(w,s,2000));
    s.draws=800;
    assert(p.decide(w,s,2000));
    p.submitted(s,w,2000); ++s.cuts;
    assert(s.queuedUntil==5000 && s.edges[0]==800);
    s.draws=1100;
    assert(!p.decide(w,s,3499) && p.decide(w,s,3500));
    s.adaptive=true;
    uint64_t stamps[]={0,1600000,2000000,3500000};
    p.learn(s,stamps,1.);
    assert(p.estimate(0,640,w)==1280 && p.estimate(896,1024,w)==640);
    s.draws=3600;
    assert(!p.decide(w,s,6000));
    s.draws=2500; s.cuts=maxCuts;
    assert(!p.decide(w,s,6000));
    w.last+=30; w.gpu=390000;
    p.observe(w,40000); assert(p.enabled);
    w.last+=30; w.extent=1080;
    p.observe(w,80000);
    assert(!p.enabled && !p.ready(s,80001) && !p.cost[0]);
    p.learn(s,stamps,1.); assert(!p.cost[0]);
    w.last+=30; w.gpu=480000; w.replay=520000;
    p.observe(w,120000); assert(!p.enabled);
}
static void parts();
static void plan();
static void check_lead();
static void costs();
static void jobs();
static void groups() {
    using namespace xc::threads;
    int calls=0;
    uint64_t available=tested,selected=0;
    auto read=[&](uint64_t* m){*m=available; return 0;};
    auto set=[&](uint64_t m){++calls; selected=m; return 0;};
    auto fail=[](uint64_t){return -1;};
    assert(!start(false,read,set) && !start(true,read,fail));
    available=0xfff;
    assert(!start(true,read,set) && place(replay,set) && calls==0);
    available=tested;
    assert(start(true,read,set) && selected==workers);
    assert(place(submit,set) && selected==submit && calls==2);
    assert(place(submit,set) && !place(0x2000,set) && calls==2);
    assert(!place(replay,fail) && place(replay,set) && selected==replay && calls==3);
}
static void waits() {
    constexpr int expired=2;
    for(unsigned flags=0;flags<16;++flags) {
        int polls=0, pauses=0, blocking=0;
        const uint64_t timeout=(flags&2)?UINT64_MAX:123;
        auto wait=[&](uint64_t ns) {
            if(!ns) {++polls; return expired;}
            assert(ns==timeout);
            ++blocking;
            return 0;
        };
        assert(xc::ps5::wait_timeline(flags&1,timeout,(flags&4)?2:1,flags&8,
            expired,wait,[&]{++pauses;})==0);
        assert(polls==(flags==15?64:0) && pauses==polls && blocking==1);
    }
    for(int result:{0,-4}) {
        int calls=0;
        auto wait=[&](uint64_t ns){assert(!ns);return ++calls==3?result:expired;};
        assert(xc::ps5::wait_timeline(true,UINT64_MAX,2,true,expired,wait,[]{})==result && calls==3);
    }
}
static void ring_ranges() {
    xc::ps5::RingRanges<2> ranges;
    assert(ranges.disjoint(64,1));
    assert(!ranges.disjoint(0,0) && !ranges.disjoint(UINT64_MAX,1));
    assert(ranges.add(64,16) && ranges.add(48,16) && ranges.add(70,26));
    assert(ranges.count==1 && ranges.disjoint(0,48) && ranges.disjoint(96,16));
    assert(!ranges.disjoint(47,2) && !ranges.disjoint(95,2) && !ranges.disjoint(0,256));
    assert(ranges.add(512,16) && !ranges.add(1024,16) && !ranges.disjoint(2048,8));
    ranges.clear();
    assert(!ranges.add(UINT64_MAX-1,2) && !ranges.disjoint(64,16));
    ranges.clear();
    assert(!ranges.count && ranges.disjoint(64,16));
}
int main() { ring_ranges(); samples(); parts(); plan(); adaptive(); check_lead(); costs(); jobs(); groups(); waits(); }

static void parts() {
    Policy fixed{400,true,false,0,2,3200};
    assert(fixed.step(0)==3200 && fixed.step(1)==400 && !fixedReady(fixed.step(2),401,2,fixed.cap));
    fixed.interval=0;
    assert(fixed.step(0)==0);
    fixed.interval=-1;
    assert(fixed.step(0)==-1);
    static_assert(dynamicOffset(256,128)==256 && dynamicOffset(256,UINT64_MAX)==0);
    static_assert(dynamicOffset(uint64_t(UINT32_MAX)+1,64)==0);
    struct Binding { unsigned binding,descriptorType; };
    const Binding shuffled[]={{6,1},{4,0},{3,1},{5,1}};
    assert(offsetSlot(shuffled,6,1)==2 && offsetSlot(shuffled,3,1)==0 && offsetSlot(shuffled,5,1)==1);
    static_assert(!fixedReady(400,399,0,16) && fixedReady(400,400,0,16));
    static_assert(fixedReady(400,428,9,16) && !fixedReady(400,410,16,32));
    static_assert(!fixedReady(0,900,0,16) && !fixedReady(-1,900,0,16));
    static_assert(!fixedReady(400,410,2,2));
    Parts<int> slots[72];
    int allocated=0;
    for (int i=0;i<7200;++i) {
        auto& p=slots[i%72]; p.reset();
        auto alloc=[&]{return ++allocated;};
        auto ok=[](int){return true;};
        for (unsigned j=0;j<fixedLimit;++j) { assert(p.prepare(alloc,ok)); p.commit(-1); }
        assert(!p.prepare(alloc,ok));
    }
    assert(allocated==72*fixedLimit);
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
