// SPDX-License-Identifier: GPL-3.0-or-later
#include "../engine/compiler/startup_heaps.hpp"
#include <cassert>
#include <thread>
#include <array>
using xc::compiler::StartupHeaps;

static int steps=0;
static int configure(int name,int value) {
    if(!steps) assert(name==-2 && value==(8<<20));
    else assert(steps==1 && name==-3 && value==(2<<20));
    ++steps;
    return 1;
}
static int refuse(int name,int) {assert(name==-2);return 0;}
int main() {
    using Settings=xc::compiler::HeapTuning<configure>;
    using Default=xc::compiler::HeapTuning<refuse>;
    Default::before_create();
    assert(!Default::applied);
    int blocks[10]{};
    StartupHeaps heaps;
    auto visit=[&](void* p,size_t pad) {
        auto i=static_cast<int*>(p)-blocks;
        assert(!pad && i>=0 && i<8);
        ++blocks[i];
        return i%2;
    };
    heaps.remember(nullptr,0,1);
    heaps.remember(blocks+8,1,1);
    heaps.remember(blocks+9,0,0);
    assert(heaps.trim(visit).visited==0);
    std::array<std::thread,8> crew;
    for(unsigned i=0;i<8;++i) crew[i]=std::thread([&,i]{
        Settings::before_create();
        assert(Settings::applied && steps==2);
        for(unsigned j=0;j<1000;++j) heaps.remember(blocks+i,0,1);
    });
    for(auto& t:crew)t.join();
    heaps.remember(blocks+8,0,1);
    const auto stats=heaps.trim(visit);
    assert(stats.visited==8 && stats.released==4);
    for(unsigned i=0;i<8;++i) assert(blocks[i]==1);
    assert(!blocks[8] && !blocks[9]);
}
