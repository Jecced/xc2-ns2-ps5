// SPDX-License-Identifier: GPL-3.0-or-later
#include "../engine/motion_clock.hpp"
#include "../engine/motion_plan.hpp"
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
    // 匀速时每张图应该前进接近一个刷新周期，补帧两侧的真实视图前进两个。
    using namespace xc::ps5;
    MotionPlan plan;
    constexpr int64_t refresh=16683333;
    constexpr double tick=refresh*1e-9;
    // 主循环每次少算 12 微秒时，一分钟累计会漏掉两个以上刷新周期。
    // 模拟 59.94 Hz、真实 55.5 帧，检验校准不会积累误差，也不改变变速帧。
    {
        MotionInterval interval;
        uint64_t stamp=1000000000;
        assert(interval.sample(.016f,stamp)==.016f);
        double wall=0, calibrated=0, game=0;
        for (int i=0;i<120000;++i) {
            unsigned ns=i&1 ? 22400000 : 13600000;
            stamp+=ns;
            float t=float((ns-12000)*1e-9);
            wall+=ns*1e-9;
            game+=t;
            calibrated+=interval.sample(t,stamp);
        }
        assert(wall-game>1.4 && std::abs(calibrated-wall)<.00015);
        assert(interval.sample(.012f,stamp+=17000000)==.012f);
        assert(interval.sample(.017f,0)==.017f);
        assert(interval.sample(.017f,stamp+=17100000)==.017f);
        assert(interval.sample(.017f,stamp-=2000)==.017f);
        assert(interval.sample(.0334f,stamp+=33200000)==.0334f);
        assert(interval.sample(.003f,stamp+=2900000)==.003f);
        assert(std::isnan(interval.sample(std::numeric_limits<float>::quiet_NaN(),stamp+=17000000)));
    }
    for (double fps : {60.,59.94,57.,55.,53.,50.,48.,45.,40.,37.}) {
        for (double wobble : {0.,.005}) {
            c.reset();
            plan.reset();
            unsigned history[2]{},pairs=0;
            raw=applied=0;
            for (int i=0;i<12000;i++) {
                float t=float(1./fps+(i%2?wobble:-wobble));
                float dt=plan.advance(t,c.advance(t,true),refresh);
                assert(dt>=.016f && dt<=.03275f);
                assert(plan.current==history[i&1]);
                history[i&1]=dt>.03f?2:1;
                if(plan.current==2) ++pairs;
                raw+=t;
                applied+=dt;
                assert(std::abs(raw-applied)<tick+.002);
            }
            assert(std::abs(applied-raw)<tick+.002);
            assert(std::abs((12000+pairs)*tick-raw)<3*tick || (fps==60 && !pairs));
            if(fps>=59.94) assert(pairs==0);
        }
    }
    // 只有新收到的等待样本才改变双步时机。极端样本不能不断推迟或提前。
    plan.reset();
    plan.advance(.020f,.020f,refresh,20000);
    assert(plan.threshold==.68);
    for (int i=0;i<32;++i) plan.advance(.020f,.020f,refresh,15000);
    assert(plan.threshold==1.66);
    plan.advance(.020f,.020f,refresh,3000);
    plan.advance(.020f,.020f,refresh);
    assert(plan.threshold==1.66);
    for (int i=0;i<100;++i) plan.advance(.020f,.020f,refresh,0);
    assert(plan.threshold==.32);
    plan.advance(.020f,.020f,0);
    assert(plan.threshold==.68 && !plan.current);
    for (int sample : {0,500,7000,20000}) {
        plan.reset();
        c.reset();
        raw=applied=0;
        int feedback=-1;
        for (int i=0;i<120000;++i) {
            float t=(i%2?.0238f:.0169f);
            unsigned previous=plan.previous;
            float dt=plan.advance(t,c.advance(t,true),refresh,feedback);
            assert(plan.current==previous && plan.pending);
            feedback=plan.current==2 ? sample : -1;
            raw+=t;
            applied+=dt;
            assert(std::abs(applied-raw)<1.8*tick+1e-6);
        }
    }
    // 4K 实测的三个单帧波动。它们不能让已经安排好的两次更新丢失。
    for (float spike : {.033264f,.033809f,.033599f,.040f}) {
        plan.reset();
        c.reset();
        for (int i=0;i<80;i++) {
            const float t=.0204f;
            plan.advance(t,c.advance(t,true),refresh);
        }
        for (int i=0;i<8 && plan.pending!=2;++i)
            plan.advance(.0204f,c.advance(.0204f,true),refresh);
        assert(plan.pending==2);
        const auto first=plan.previous;
        const auto second=plan.pending;
        const float applied_spike=plan.advance(spike,c.advance(spike,true),refresh);
        assert(plan.current==first && !plan.saturated);
        assert(applied_spike<=.03275f && plan.pending);
        plan.advance(.018f,c.advance(.018f,true),refresh);
        assert(plan.current==second && plan.pending);
    }
    // 模拟主线程在场景不变时停顿一小段。连续画面已经包含之前的步长，
    // 必须按原顺序送出。持续超载或真正的暂停仍应退出。
    for (float spike : {.0495f,.0558f,.0572f,.065f}) {
        for (int wait : {0,2000,11000}) {
            c.reset();
            plan.reset();
            raw=applied=0;
            int feedback=-1;
            for (int i=0;i<120000;++i) {
                unsigned previous=plan.previous;
                float t=i%200==75 ? spike : (i%2?.0214f:.0179f);
                float dt=plan.advance(t,c.advance(t,true),refresh,feedback);
                feedback=plan.current==2 ? wait : -1;
                assert(plan.pending && plan.current==previous);
                assert(plan.late>=0 && plan.late<=4*tick);
                assert(dt>=.016f && dt<=.03275f);
                raw+=t;
                applied+=dt;
                assert(std::abs(applied-raw)<4.86*tick);
                assert(std::abs(applied-raw+plan.phase+plan.carry+plan.late)<1e-6);
                if (i%200==195) assert(std::abs(applied-raw)<1.8*tick);
            }
        }
    }
    // 离开场景会丢弃旧时间差。首帧尚无连续视图，不能追补暂停期间的缺口。
    plan.reset();
    assert(plan.advance(.056f,.056f,refresh)==.056f && !plan.late);
    for (int i=0;i<30;++i) plan.advance(.020f,.020f,refresh);
    plan.advance(.056f,.056f,refresh);
    assert(plan.late>0);
    plan.advance(.020f,.020f,0);
    assert(!plan.late && !plan.previous && !plan.pending && !plan.current);
    assert(plan.advance(.052f,.052f,refresh)==.052f && !plan.late);
    // 连续过载时限制待回收的总量。减负和恢复正常节奏后必须能重新接管。
    for (int freq : {4,24,200}) {
        plan.reset();
        c.reset();
        raw=applied=0;
        for (int i=0;i<120000;++i) {
            float t=i<119000 && i%freq==2 ? .056f : (i%2?.0214f:.0179f);
            float dt=plan.advance(t,c.advance(t,true),refresh);
            raw+=t;
            applied+=dt;
            assert(plan.late>=0 && plan.late<=4*tick);
            assert(std::abs(raw-applied)<5.81*tick);
            if (i>=119500) assert(plan.current && !plan.late && !plan.saturated);
        }
        assert(std::abs(raw-applied)<1.8*tick);
    }
    // 在负载边界来回波动时不要反复改变调度。高负载时只沿用滤波和原有自适应送显。
    plan.reset();
    for (int i=0;i<300;++i) {
        unsigned previous=plan.previous;
        plan.advance(.0315f,.0315f,refresh);
        assert(plan.current==previous);
    }
    assert(plan.saturated && !plan.current);
    for (int i=0;i<300;++i) {
        float t=plan.advance(i&1?.029f:.023f,.026f,refresh);
        assert(plan.saturated && !plan.current);
        if(i>100) assert(std::abs(t-.026f)<1e-6);
    }
    for (int i=0;i<300;++i) plan.advance(.0175f,.0175f,refresh);
    assert(!plan.saturated && plan.current);
    for (int i=0;i<300;++i) {
        plan.advance(i&1?.029f:.023f,.026f,refresh);
        assert(!plan.saturated && plan.current);
    }
    // 连续运行多次轻重负载切换，跨分支的时间尾差也不能累计。
    for(int length : {48,100,161,320}) {
        plan.reset();
        c.reset();
        double debt=0;
        for(int i=0;i<120000;++i) {
            float t=(i/length%2?.0201f:.0178f)+(i%2?.004f:-.004f);
            float dt=plan.advance(t,c.advance(t,true),refresh);
            debt+=double(t)-dt;
            assert(std::abs(debt)<tick*1.25);
        }
    }
    // 累计误差要与原始时间比较。滤波器遇到超过 1/30 的输入会自行复位。
    // 即使在连续过载、限幅和重新接管之间反复切换，也不能丢掉之前的余量。
    for (int length : {48,100,161,320}) {
        for (int series=0;series<4;++series) {
            plan.reset();
            c.reset();
            double elapsed=0,used=0;
            for (int i=0;i<120000;++i) {
                bool slow=(i/length)%2;
                float t=series==0 ? (slow?.0316f:.0178f)+(i%2?.0015f:-.0015f) :
                        series==1 ? (slow?.0355f:.0196f)+(i%2?.0015f:-.0015f) :
                        series==2 ? (slow?.0326f:.023f) :
                                    (i%length?.0204f:.033809f);
                unsigned previous=plan.previous;
                float dt=plan.advance(t,c.advance(t,true),refresh);
                assert(plan.current==previous);
                assert(dt>=.003f && dt<=std::max(t,1.f/30));
                elapsed+=t;
                used+=dt;
                assert(std::abs(elapsed-used)<=tick*1.8+1e-6);
                assert(std::abs(elapsed-used-plan.phase-plan.carry)<1e-6);
            }
        }
    }
    for (auto hz : {0,8333333,20000000,33333333}) {
        assert(plan.advance(.023f,.018f,hz)==.018f && !plan.current);
    }
    for (float v : {0.f,-.02f,.001f,.067f,.5f,std::numeric_limits<float>::quiet_NaN()}) {
        for(int i=0;i<4;i++) plan.advance(.022f,.020f,refresh);
        assert(plan.current);
        assert(plan.advance(v,.021f,refresh)==.021f && !plan.current);
        for(int i=0;i<240;i++) plan.advance(.031f,.031f,refresh);
        assert(plan.advance(.031f,.031f,refresh)==.031f && !plan.current);
        plan.reset();
    }
    {
        MotionScope first(2);
        { MotionScope inner(1); assert(rendering_span==1); }
        assert(rendering_span==2);
    }
    assert(!rendering_span);
    std::puts("镜头时钟通过匀速、速率变化、补帧对齐、累计时间、暂停和异常值检查");
}
