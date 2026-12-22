// SPDX-License-Identifier: GPL-3.0-or-later
#include <xc/runtime.hpp>
#include <algorithm>
#include <cmath>

namespace xc {
// 移植自 Savage Wind 第 11 批的 runtime/ps5/haptics.c，使用外部提供的 PCM 缓冲区。
bool Haptics::render(Band low, Band high, int percent, std::span<int16_t> pcm) {
    if (pcm.size()%2) return false;
    Band bands[]{low,high};
    const float gain=std::clamp(percent,0,100)*0.01f;
    const float tau=6.28318530718f;
    for (unsigned j=0;j<2;++j) {
        auto& [a,hz]=bands[j];
        a=std::isfinite(a) ? std::clamp(a,0.f,1.f) : 0;
        a=gain*(a+std::sqrt(a))*0.5f;
        hz=std::isfinite(hz) && hz>0 ? std::clamp(hz,20.f,1200.f) : (j ? 200.f : 80.f);
    }
    for (size_t i=0;i<pcm.size();i+=2) {
        float x[2]{};
        for (unsigned j=0;j<2;++j) {
            envelope[j]+=(bands[j].amplitude-envelope[j])*0.018f;
            if (envelope[j]<0.00001f) { envelope[j]=0; continue; }
            x[j]=envelope[j]*std::sin(phase[j]);
            phase[j]+=bands[j].hz*(tau/48000);
            if (phase[j]>=tau) phase[j]-=tau;
        }
        for (unsigned c=0;c<2;++c)
            pcm[i+c]=static_cast<int16_t>((0.68f*x[c]+0.20f*x[c^1])*32767);
    }
    return true;
}

void FrameTimes::push(uint64_t ns) {
    window[index]=static_cast<uint32_t>(std::min<uint64_t>(ns/1000,UINT32_MAX));
    index=(index+1)%window.size();
    if (used<window.size()) ++used;
}

Summary FrameTimes::summarize(uint32_t budget_us) const {
    if (!used) return {};
    auto sorted=window;
    std::sort(sorted.begin(),sorted.begin()+used);
    auto end=sorted.begin()+used;
    unsigned slow=(used+99)/100;
    uint64_t sum=0;
    for (unsigned i=0;i<slow;i++) sum+=sorted[used-1-i];
    return {used,sorted[(used-1)/2],sorted[(99*used-1)/100],sorted[used-1],
            static_cast<uint32_t>(end-std::upper_bound(sorted.begin(),end,budget_us)),
            sorted[(95*used-1)/100],sum ? slow*1e6/sum : 0};
}
} // namespace xc
