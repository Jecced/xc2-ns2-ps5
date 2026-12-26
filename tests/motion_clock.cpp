// SPDX-License-Identifier: GPL-3.0-or-later
#include "../engine/motion_clock.hpp"
#include <cassert>
#include <cmath>
#include <limits>
#include <cstdio>

int main() {
    using xc::ps5::MotionClock;
    constexpr double p=MotionClock::period;
    MotionClock c;
    double raw=0,applied=0,worst=0,motion=0;
    for (int i=0;i<12000;i++) {
        float t=static_cast<float>(p+(i%2?.006:-.006));
        float dt=c.advance(t,true);
        raw+=t;
        applied+=dt;
        if (i>=120) worst=std::max(worst,std::abs(dt-p));
        assert(std::abs(raw-applied)<=p+1e-6);
    }
    assert(worst<.00003);
    assert(std::abs(applied-raw)<.008);
    c.reset();
    raw=applied=0;
    for (int i=0;i<4000;i++) {
        double base=i<1000?p:i<2000?.018:i<3000?.022:p;
        float t=static_cast<float>(base+(i%2?.004:-.004));
        float dt=c.advance(t,true);
        if (i%1000>400) assert(std::abs(dt-base)<.00008);
        raw+=t;
        applied+=dt;
        assert(std::abs(raw-applied)<=p+1e-6);
        // 模拟松开摇杆。步长仍有效，但不会外加任何角位移。
        if (i<1000) motion+=90*dt;
    }
    assert(std::abs(motion-1000*p*90)<1.);
    // 真实的 60.00 Hz 与 59.94 Hz 会有微小差异，长期运行不应越跑越慢。
    for (double fps : {60.,59.94,57.,48.,40.,31.}) {
        c.reset();
        raw=applied=0;
        for (int i=0;i<20000;i++) {
            float t=static_cast<float>(1./fps);
            float dt=c.advance(t,true);
            raw+=t;
            applied+=dt;
            assert(std::abs(applied-raw)<=p+1e-6);
            if (i>400) assert(std::abs(dt-t)<.00001);
        }
        assert(std::abs(applied-raw)<.001);
    }
    // 持续变化的负载下，每个连续段的累计差都不超过一个显示周期。
    c.reset();
    raw=applied=0;
    for (int i=0;i<20000;i++) {
        float t=static_cast<float>(.003+((i*1297)%30001)*1e-6);
        float dt=c.advance(t,true);
        assert(dt>=.003f && dt<=1.f/30);
        raw+=t;
        applied+=dt;
        assert(std::abs(applied-raw)<=p+1e-6);
    }
    for (float v : {0.f,-.02f,.001f,1.f/30,.034f,.5f,3.f,std::numeric_limits<float>::infinity()}) {
        c.advance(.024f,true);
        assert(c.advance(v,true)==v);
        assert(std::abs(c.advance(float(p),true)-p)<1e-7);
        c.advance(.012f,true);
        assert(c.advance(.023f,false)==.023f);
        assert(std::abs(c.advance(float(p),true)-p)<1e-7);
    }
    assert(std::isnan(c.advance(std::numeric_limits<float>::quiet_NaN(),true)));
    assert(std::abs(c.advance(float(p),true)-p)<1e-7);
    std::puts("镜头时钟通过匀速、速率变化、累计时间、暂停和异常值检查");
}
