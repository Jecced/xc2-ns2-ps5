// SPDX-License-Identifier: GPL-3.0-or-later
#include "../engine/pipeline_predict.hpp"
#include <cassert>
using namespace xc::ps5::predict;
int main() {
    std::vector<uint32_t> words{0x07230203,0,0,0,0, (4u<<16)|15,0,1,0,
        (4u<<16)|71,4,30,1,(3u<<16)|22,1,32,(4u<<16)|23,2,1,3,
        (4u<<16)|32,3,1,2,(4u<<16)|59,3,4,1};
    auto vs=inspect(words,true);
    assert(vs.valid && vs.types==48 && !inspect(words,false).valid);
    words[12]=16;
    assert(!inspect(words,true).valid);
    words[12]=1; words.pop_back();
    assert(!inspect(words,true).valid);
    Interface fs{4,true};
    Model m;
    m.learn({{1,2,0},0,0},vs,fs);
    m.learn({{1,3,0},0,0},vs,fs);
    assert(m.rank({1,3,0},vs,fs).empty());
    assert(m.rank({1,4,0},vs,fs)==std::vector<unsigned>{0});
    assert(m.rank({1,4,2},vs,fs).empty());
    assert(m.rank({1,4,0},vs,{12,true}).empty());
    assert(m.rank({1,4,0},{},fs).empty());
    assert(m.variants({1,4,0},vs,fs)==std::vector<unsigned>{0});
    assert(m.variants({1,3,0},vs,fs).empty());
    Model other;
    Interface bad{1ull<<60,true};
    other.learn({{1,2,0},0,0},bad,fs);
    assert(other.variants({1,4,0},bad,fs).empty());
    Model mixed;
    for(unsigned i=0;i<12;++i) mixed.learn({{1,10+i,0},0,i},{0,true},fs);
    auto multiple=mixed.variants({1,30,0},{0,true},fs);
    assert(multiple.size()==3 && multiple==mixed.variants({1,30,0},{0,true},fs));
    assert(mixed.variants({50,30,0},{0,true},fs).size()==1);
    assert(mixed.variants({50,30,0},{0,true},{1,true}).empty());
}
