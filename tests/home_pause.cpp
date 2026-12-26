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
