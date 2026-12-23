// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "gpu_wait.hpp"
#include "present.hpp"
#include <memory>
#include <new>

namespace xc::ps5 {
// 只在对照测试中启用。记录真实帧送显调用返回间隔，不能当作电视扫描间隔。
class PaceTrace {
    struct Row {
        uint64_t frame, elapsed, delta;
        int guest;
        unsigned slot, image;
        uint64_t wait, fence, acquire, lock, submit, pair, present, upload;
    };
    static constexpr unsigned limit=4096;
    std::unique_ptr<Row[]> rows;
    unsigned count=0;
    bool initialized=false;
    uint64_t stamp[16]{}, origin=0, previous=0;
    struct Group { uint64_t frames=0, sum[9]{}; };
    Group profile[4]{};
    double uploads=0;
    uint64_t us(unsigned i) const { return (stamp[i]-stamp[i-1])/1000; }
    void dump() {
        for (unsigned i=0;i<4;i++) {
            const auto& g=profile[i];
            if (!g.frames) continue;
            auto mean=[&](unsigned j){return (unsigned long long)(g.sum[j]/g.frames/1000);};
            NXLOG_I("xc2.stage","mod=%u n=%llu record=%llu overlay=%llu fg=%llu finish=%llu endcmd=%llu build=%llu latency=%llu poll=%llu gap=%llu",
                i,(unsigned long long)g.frames,mean(0),mean(1),mean(2),mean(3),mean(4),mean(5),mean(6),mean(7),mean(8));
        }
        NXLOG_I("xc2.trace","end_us=%llu count=%u", (unsigned long long)((now()-origin)/1000),count);
        for (unsigned i=0;i<count;++i) {
            const auto& r=rows[i];
            NXLOG_I("xc2.frame","%llu %llu %llu %d %u %u %llu %llu %llu %llu %llu %llu %llu %llu",
                (unsigned long long)r.frame,(unsigned long long)r.elapsed,(unsigned long long)r.delta,
                r.guest,r.slot,r.image,(unsigned long long)r.wait,(unsigned long long)r.fence,
                (unsigned long long)r.acquire,(unsigned long long)r.lock,(unsigned long long)r.submit,
                (unsigned long long)r.pair,(unsigned long long)r.present,(unsigned long long)r.upload);
        }
        rows.reset();
    }
public:
    void begin() {
        if (!initialized) {
            initialized=true;
            if (nxrt::config_get_bool("ps5","bench_enabled",false) &&
                nxrt::config_get_bool("ps5","pace_trace",false)) {
                rows.reset(new(std::nothrow) Row[limit]);
                origin=now();
            }
        }
        mark(0);
    }
    void mark(unsigned i) { if (rows) stamp[i]=now(); }
    void end(uint64_t frame,unsigned slot,unsigned image,bool real) {
        if (!rows) return;
        if (!real) { previous=0; return; }
        const auto t=stamp[8];
        const auto total=nxrt::hitch_phase_total_ms(nxrt::kHpRenderUpload);
        const auto guest=rendering_slot;
        if (previous && t>previous) {
            if (t-origin>=26000000000ull) {
                auto& g=profile[unsigned(frame%31==0)+2*unsigned(frame%60==0)];
                ++g.frames;
                g.sum[0]+=stamp[9]-stamp[3];
                for (unsigned j=1;j<=6;j++) g.sum[j]+=stamp[9+j]-stamp[8+j];
                g.sum[7]+=stamp[4]-stamp[15];
                g.sum[8]+=stamp[0]-previous;
            }
            rows[count++]={frame,(t-origin)/1000,(t-previous)/1000,guest.index,slot,image,
                guest.wait_us,us(1),us(3),us(5),us(6),us(7),us(8),
                total>=uploads ? uint64_t((total-uploads)*1000.0) : 0};
        }
        previous=t;
        uploads=total;
        if (count==limit || t-origin>=60000000000ull) dump();
    }
};
}
