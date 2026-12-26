// SPDX-License-Identifier: GPL-3.0-or-later
#include "../engine/home_pause.hpp"
#include "../engine/flight.hpp"
#include <cassert>
using namespace xc::ps5;
int main() {
    ShellStatus s{};
    s.overlay=1;
    assert(!s.away(0));
    s.background=1;
    assert(s.away(0) && !s.away(-1));
    s.background=255;
    assert(!s.away(0));
    HomeClock clock;
    uint64_t raw=123;
    auto read=[&]{return raw;};
    clock.change(true,read);
    assert(!clock.stalled(100,11814000100ull));
    raw+=600000;
    clock.change(true,read);
    assert(clock.tick(read)==123);
    std::atomic<bool> in{},out{};
    std::thread media([&]{in=true; clock.wait_media(); out=true;});
    while (!in) std::this_thread::yield();
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    assert(!out);
    clock.change(false,read);
    assert(!clock.stalled(11814000100ull,11814000101ull));
    assert(!clock.stalled(100,6000000100ull));
    assert(clock.stalled(100,6000000101ull));
    Flight gpu;
    gpu.stage="submitted";
    gpu.frame=71;
    assert(!gpu.waiting_for_game(100,6000000101ull));
    gpu.last_setup_frame=gpu.frame.load();
    assert(gpu.waiting_for_game(100,6000000101ull));
    assert(gpu.waiting_for_game(100,30000000100ull));
    assert(!gpu.waiting_for_game(100,30000000101ull));
    assert(!gpu.waiting_for_game(100,99));
    gpu.error=-4;
    assert(!gpu.waiting_for_game(100,6000000101ull));
    gpu.error=0;
    ++gpu.timeouts;
    assert(!gpu.waiting_for_game(100,6000000101ull));
    gpu.timeouts=0;
    gpu.stage="slot_fence";
    assert(!gpu.waiting_for_game(100,6000000101ull));
    ++gpu.frame;
    gpu.stage="submitted";
    assert(!gpu.waiting_for_game(100,6000000101ull));
    unsigned beats=0;
    auto beat=[&]{
        assert(gpu.waiting_for_game(100,6000000101ull));
        ++beats;
    };
    // 常规帧、错误、超时、未成功送显和跳过帧号均不能刷新计时。
    gpu.begin(73,beat);
    for(unsigned i=0;i<4;++i) {
        gpu.last_setup_frame=gpu.frame.load();
        gpu.stage=i==2?"record":"submitted";
        gpu.error=i==0?-4:0;
        gpu.timeouts=i==1;
        gpu.begin(gpu.frame.load()+(i==3?2:1),beat);
        assert(gpu.last_setup_frame==UINT64_MAX && !beats);
    }
    gpu.last_setup_frame=gpu.frame.load();
    const auto first=gpu.frame.load()+1;
    gpu.begin(first,beat);
    assert(beats==1 && gpu.frame==first && gpu.last_setup_frame==UINT64_MAX);
    gpu.stage="record";
    assert(!gpu.waiting_for_game(100,6000000101ull));
    assert(!clock.stalled(6000000101ull,12000000101ull));
    assert(clock.stalled(6000000101ull,12000000102ull));
    gpu.begin(first,beat);
    gpu.begin(first+1,beat);
    assert(beats==1);
    media.join();
    assert(clock.tick(read)==123 && out);
    for (unsigned i=0;i<1000;++i) {
        raw+=10;
        clock.change(true,read);
        raw+=i+1;
        clock.change(false,read);
        assert(clock.tick(read)==123+10*(i+1));
    }
}
