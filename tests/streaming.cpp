// SPDX-License-Identifier: GPL-3.0-or-later
#include "../engine/upload_budget.hpp"
#include "../engine/gpu_wait.hpp"
#include "../engine/submit_policy.hpp"
#include "../engine/submission_memory.hpp"
#include "../engine/first_use.hpp"
#include <cassert>
#include <deque>
#include <array>
using namespace xc::ps5;
int main() {
    static_assert(UploadMemory::base*UploadMemory::slots==(16ull<<20));
    static_assert(UploadMemory::chunk*UploadMemory::idle==(64ull<<20));
    static_assert(UploadMemory::fits(0,UploadMemory::base));
    static_assert(!UploadMemory::fits(0,UploadMemory::base+1));
    static_assert(UploadMemory::fits(UploadMemory::base-16,16));
    static_assert(!UploadMemory::fits(UploadMemory::base-16,17));
    static_assert(!UploadMemory::fits(1,UINT64_MAX) && !UploadMemory::fits(UINT64_MAX,1));
    {
        using R=UploadAttempt::Result;
        UploadAttempt a;
        unsigned calls=0;
        auto none=[&](uint64_t){ ++calls; return R::exhausted; };
        for (int i=0;i<22037;++i) assert(!a.acquire(2048,none));
        assert(calls==4);
        a={}; calls=0;
        assert(!a.acquire(3ull<<20,none) && calls==1);
        assert(a.acquire(128,[&](uint64_t n) {
            ++calls;
            assert(n<=2ull<<20);
            return n==512ull<<10 ? R::ready : R::exhausted;
        }) && calls==3);
        assert(!a.acquire(700000,none) && calls==3);
        a={}; calls=0;
        assert(!a.acquire(1,[&](uint64_t){ ++calls;return R::fatal; }));
        assert(!a.acquire(1,none) && calls==1);
        a={};
        assert(a.acquire(UploadMemory::chunk,[](uint64_t n){assert(n==UploadMemory::chunk);return R::ready;}));
    }
    SubmitPolicy q;
    q.automatic=true;
    assert(q.dispatch(1,true,false));
    q.submitted(1,10000,80);
    assert(q.dispatch(1,false,false) && !q.dispatch(1,true,false));
    assert(q.dispatch(2,true,true) && q.dispatch(4,true,false));
    q.submitted(4,0,11000);
    assert(!q.dispatch(2,false,false) && q.dispatch(2,false,true));
    assert(!q.present() && q.slow==1 && q.dispatch(1,false,false));
    for(unsigned i=0;i<8;i++) {
        q.submitted(1,0,50);
        assert(!q.dispatch(2,false,false));
        q.present();
    }
    q.submitted(1,0,50);
    assert(q.dispatch(1,false,false));
    assert(q.records==14 && q.calls==11 && q.max_driver==11000 && q.max_lock==10000);
    q.reported();
    assert(q.records==0 && q.slow==0 && q.automatic);
    for(unsigned i=1;i<=300;i++) assert(q.present()==(i==300));
    static_assert(use_parts(false,true,true,true));
    static_assert(!use_parts(true,true,true,true) && !use_parts(false,true,false,true));
    static_assert(!use_parts(false,false,true,true) && !use_parts(false,true,true,false));
    constexpr uint64_t known[]={1,2,3}, changed[]={1,2,0}, other[]={4,2,3}, single[]={1,0,0};
    static_assert(same_program(known,known) && !same_program(known,changed));
    static_assert(!same_program(known,other) && !same_program(single,single));
    static_assert(schedule_parts(100,60,3) && !schedule_parts(100,61,3));
    static_assert(schedule_parts(318,0,1) && !schedule_parts(318,1,1) && !schedule_parts(0,0,4));
    static_assert(!preview_parts(false,3,2,100,0,1) && !preview_parts(true,0,0,0,0,1));
    static_assert(preview_parts(true,13,2,100,20,3) && !preview_parts(true,14,2,100,0,1));
    static_assert(!preview_parts(true,10,9,100,21,3) && !preview_parts(true,10,9,310,9,1));
    static_assert(link_room(384,0) && !link_room(384,1) && !link_room(381,4));
    for(unsigned mask=0;mask<16;mask++) {
        unsigned freed=0;
        auto release=[&](unsigned handle){
            assert((handle&mask) && !(freed&handle));
            freed|=handle;
        };
        auto link=[&](bool fail) {
            LinkParts<unsigned,decltype(release)> tmp(release);
            for(unsigned i=0;i<4;i++) {
                if(mask&(1u<<i)) tmp.owned[i]=1u<<i;
                if(fail && i==1) return;
            }
            assert(!freed);
        };
        link(true);
        assert(freed==(mask&3));
        freed=0;
        link(false);
        assert(freed==mask);
    }
    struct Job { int st[3]; int id; };
    std::deque<Job> cold={{{1,2,0},1},{{1,2,3},2},{{1,2,0},3},{{1,4,0},4}};
    std::deque<Job> hot={{{1,5,0},5}};
    const std::array<int,3> program={1,2,0};
    promote(cold,hot,program);
    promote(cold,hot,program);
    assert(cold.size()==2 && cold[0].id==2 && cold[1].id==4);
    assert(hot.size()==3 && hot[0].id==5 && hot[1].id==1 && hot[2].id==3);
    std::atomic<uint64_t> done{10};
    assert(publish_completed(done,12)==12);
    assert(publish_completed(done,11)==12 && done==12);
    pending_slot={&done,0,3500};
    assert(consume_slot(&done,1).index==-1 && consume_slot(&done,0).index==-1);
    pending_slot={&done,0,3500};
    {
        RenderSlotScope scope(consume_slot(&done,0));
        assert(rendering_slot.index==0 && rendering_slot.wait_us==3500);
        assert(consume_slot(&done,0).index==-1);
    }
    assert(rendering_slot.index==-1);
    const UploadRank small{1,0,false,false}, large{2,0,false,true}, draw{3,0,true,true};
    const UploadRank old{4,9,false,false}, same{5,0,true,true};
    assert(draw.before(large) && large.before(small) && old.before(draw));
    assert(draw.before(same) && !same.before(draw) && !draw.before(draw));
    UploadBudget a{3,4096};
    assert(a.take(3072) && !a.take(5463) && a.take(1024));
    assert(a.left==0 && !a.take(1));
    UploadBudget next{12,4096};
    assert(next.take(5463) && !next.take(1) && next.left==0);
    UploadBudget edge{1,UINT64_MAX};
    assert(!edge.take(0) && edge.take(1) && !edge.take(1));
}
