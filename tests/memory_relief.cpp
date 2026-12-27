// SPDX-License-Identifier: GPL-3.0-or-later
#include "../engine/command_cache.hpp"
#include "../engine/texture_pressure.hpp"
#include <array>
#include <cassert>
#include <thread>
using namespace xc::ps5;
static std::atomic<unsigned> trims;
static uint8_t* block(size_t n) {
    auto* p=static_cast<uint8_t*>(std::malloc(n));
    assert(p);
    return p;
}

int main() {
    constexpr size_t MiB=1u<<20;
    Watermarks water;
    assert(!water.update(640*MiB,false));
    assert(water.update(318*MiB,false) && water.lowMemory);
    assert(!water.update(530*MiB,false) && !water.update(400*MiB,false));
    assert(!water.update(512*MiB,false) && !water.update(600*MiB,false));
    assert(water.update(512*MiB,false) && !water.lowMemory);
    assert(water.update(900*MiB,true) && water.lowMemory);
    DirectSpare spare;
    spare.offset=0;
    assert(!spare.release([](auto,auto){return false;}) && spare.offset==0);
    std::array<std::thread,8> threads;
    std::atomic<unsigned> returns{};
    for(auto& thread:threads) thread=std::thread([&]{
        spare.release([&](int64_t address,size_t n){
            assert(address==0 && n==32*MiB);
            ++returns;
            return true;
        });
    });
    for(auto& thread:threads) thread.join();
    assert(returns==1 && spare.offset==-1);
    auto failed=[](int rc){return rc!=0;};
    MemoryRelief test;
    unsigned n=0;
    assert(test.retry([&]{return ++n==1?12:0;},failed,test.pageHits)==0);
    assert(n==2 && test.pageHits==1 && test.events==1 && test.conserve());
    n=0;
    assert(test.retry([&]{++n;return 12;},failed,test.pageHits)==12);
    assert(n==2 && test.pageHits==1 && test.events==2);
    n=0;
    assert(test.retry([&]{++n;return -4;},[](int rc){return rc==-1||rc==-2;},test.gpuHits)==-4);
    assert(n==1 && test.events==2 && !test.gpuHits);
    n=0;
    assert(test.record([&]{ if(!n++) throw std::bad_alloc(); return true; }));
    assert(n==2 && test.pageHits==2);
    n=0;
    assert(!test.record([&]() -> bool { ++n; throw std::bad_alloc(); }));
    assert(n==2 && test.pageHits==2);
    assert(!test.record([]{return false;}));

    CommandCache pool;
    relief.trim.store(+[]{++trims;});
    for(unsigned i=0;i<4;i++) assert(pool.keep({block(4*MiB),4*MiB}));
    auto* rejected=block(32768);
    assert(!pool.keep({rejected,32768}));
    std::free(rejected);
    assert(pool.drain()==16*MiB && !pool.drain());
    size_t cap=0;
    uint8_t* p=nullptr;
    auto resize=[](uint8_t* ptr,size_t n){return static_cast<uint8_t*>(std::realloc(ptr,n));};
    assert(pool.grow(p,cap,0,32768,resize) && cap==32768);
    std::memset(p,0x53,cap);
    auto fail=[](uint8_t*,size_t)->uint8_t*{return nullptr;};
    auto* best=block(65536);
    assert(pool.keep({best,65536}) && pool.keep({block(MiB),MiB}));
    assert(pool.grow(p,cap,32768,32769,fail) && p==best && cap==65536 && !pool.bytes);
    assert(p[32767]==0x53 && relief.conserve() && prep_blocked(UINT64_MAX));
    assert(!pool.keep({p,cap}));
    n=0;
    assert(pool.grow(p,cap,32768,65537,[&](uint8_t* ptr,size_t bytes)->uint8_t*{
        if(++n==1) {assert(bytes==131072);return nullptr;}
        assert(bytes==69632);
        return resize(ptr,bytes);
    }));
    assert(n==2 && cap==69632 && p[32767]==0x53);
    pool.prepare();
    assert(pool.grow(p,cap,32768,2*MiB,fail));
    assert(cap==4*MiB && !pool.rescue.load() && p[32767]==0x53);
    assert(relief.cmdHits==3 && relief.rescued==1 && trims==3);
    auto* original=p;
    assert(!pool.grow(p,cap,32768,8*MiB,fail));
    assert(p==original && cap==4*MiB && p[32767]==0x53);
    assert(!pool.grow(p,cap,32768,SIZE_MAX,resize));
    std::free(p);
    relief.requested=false;
    relief.tight=false;
    for(auto& thread:threads) thread=std::thread([&]{
        for(unsigned i=0;i<200;++i) {
            auto b=pool.take(16384);
            if(!b.ptr) b={block(16384),16384};
            if(!pool.keep(b)) std::free(b.ptr);
            if(i%37==0) pool.drain();
        }
    });
    for(auto& thread:threads) thread.join();
    assert(pool.bytes<=CommandCache::limit && pool.count<=CommandCache::slots);
    pool.shutdown();
}
