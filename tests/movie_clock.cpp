// SPDX-License-Identifier: GPL-3.0-or-later
#include "../engine/movie_clock.hpp"
#include <cassert>
#include <deque>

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
    assert(late==221*ms && clock.adjusted==1);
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
    struct Frame { int64_t pts; bool eos=false; };
    std::deque<Frame> queue{{0},{33*ms},{67*ms}};
    clock={};
    clock.catch_up(queue,55000*ms);
    assert(queue.size()==3);
    clock.present(0,0);
    clock.present(33*ms,55000*ms);
    queue={{67*ms},{100*ms},{133*ms},{167*ms}};
    clock.catch_up(queue,55110*ms);
    assert(queue.size()==2 && queue.front().pts==133*ms && clock.skipped==2);
    queue={{167*ms},{200*ms,true}};
    clock.catch_up(queue,55200*ms);
    assert(queue.size()==2);
    // 模拟中间一次 72 ms 的等待，播放器按时间戳加一帧再申请，延迟必须收敛。
    clock={};
    int64_t now=0;
    for (int i=0;i<685;++i) {
        const int64_t pts=i*1000000000LL/30;
        if (i==300) now+=72*ms;
        const auto out=clock.present(pts,now);
        assert(out<=std::max(pts,now+1));
        if (i>310) assert(out==pts);
        now=out+33333333;
    }
}
