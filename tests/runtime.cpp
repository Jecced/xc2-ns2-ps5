// SPDX-License-Identifier: GPL-3.0-or-later
#include <xc/runtime.hpp>
#include "../engine/guest_string.hpp"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <unistd.h>

using namespace xc;
int main() {
    {
        using xc::ps5::guest_strcmp;
        unsigned char lhs[] = {0x80, 'a', 0, 1}, rhs[] = {0x80, 'b', 0, 2};
        assert(guest_strcmp(lhs + 2, rhs + 2) == 0);
        for (int i=0; i<256; ++i) {
            for (int j=0; j<256; ++j) {
                lhs[1] = i;
                rhs[1] = j;
                uint64_t value = guest_strcmp(lhs, rhs);
                assert(value == static_cast<uint32_t>(i - j));
            }
        }
    }
    Haptics a,b;
    std::array<int16_t,1024> x{}, y{};
    Band low{1.f,80.f}, high{.8f,200.f};
    assert(a.render(low,high,110,x));
    assert(b.render(low,high,100,std::span(y).first(512)));
    assert(b.render(low,high,100,std::span(y).last(512)));
    assert(x==y && *std::max_element(x.begin(),x.end())>10000);
    assert(!a.render(low,high,50,std::span(y).first(3)));
    for (int i=0;i<4;i++) a.render({NAN,NAN},{-1,INFINITY},0,x);
    assert(std::all_of(x.begin(),x.end(),[](auto n){return n==0;}));
    FrameTimes t;
    assert(!t.summarize().samples);
    t.push(UINT64_MAX);
    for (int i=0;i<240;i++) t.push(i<237 ? 16000000 : 25000000);
    auto s=t.summarize();
    assert(s.samples==240 && s.median_us==16000 && s.p99_us==25000 && s.over_budget==3);
    namespace fs=std::filesystem;
    auto root=fs::temp_directory_path()/("xc-test-"+std::to_string(getpid()));
    assert(fs::create_directory(root));
    auto path=root/"state";
    auto name=path.c_str();
    std::array<uint8_t,4> data{1,2,3,4}, out{};
    CacheId id{42,43,44};
    assert(save_cache(name,id,data)!=WriteResult::failed);
    assert(load_cache(name,id,out) && out==data);
    for (auto other : {CacheId{0,43,44}, CacheId{42,0,44}, CacheId{42,43,0}})
        assert(!load_cache(name,other,out));
    assert(replace_file(name,{})==WriteResult::failed);
    auto lock=path.string()+".writing";
    std::ofstream(lock)<<"other";
    assert(replace_file(name,data)==WriteResult::failed && load_cache(name,id,out));
    assert(fs::file_size(lock)==5);
    fs::remove(lock);
    std::ofstream(path,std::ios::app)<<"x";
    assert(!load_cache(name,id,out));
    fs::resize_file(path,50);
    assert(!load_cache(name,id,out));
    assert(save_cache(name,id,data)!=WriteResult::failed);
    std::fstream(path,std::ios::in|std::ios::out).seekp(-1,std::ios::end).put(0);
    assert(!load_cache(name,id,out));
    assert(replace_file(name,data)!=WriteResult::failed && fs::file_size(path)==4);
    fs::remove(path);
    fs::remove(root);
}
