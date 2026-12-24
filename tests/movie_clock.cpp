// SPDX-License-Identifier: GPL-3.0-or-later
#include "../engine/movie_clock.hpp"
#include <cassert>

int main() {
    using xc::ps5::MovieClock;
    constexpr int64_t ms=1000000;
    MovieClock clock;
    assert(clock.present(0,0)==0);
    assert(clock.present(33*ms,55600*ms)==33*ms);
    assert(clock.present(67*ms,55620*ms)==67*ms);
    assert(clock.present(100*ms,55668*ms)==100*ms);
    assert(!clock.adjusted);
    const auto late=clock.present(133*ms,55800*ms);
    assert(late==241*ms && clock.adjusted==1);
    assert(clock.present(133*ms,55850*ms)==late);
    assert(clock.present(167*ms,55850*ms)>late);
    assert(clock.present(200*ms,55850*ms)>late);
    assert(clock.present(300*ms,55851*ms)==300*ms);
    assert(clock.present(0,70000*ms)==0 && !clock.adjusted);
    clock={};
    for (int i=0;i<690;++i) {
        const auto pts=i*1000000000LL/30;
        assert(clock.present(pts,pts+90000*ms)==pts);
    }
    assert(clock.adjusted==0 && clock.frames==690);
}
