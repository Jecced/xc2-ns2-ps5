// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <xc/runtime.hpp>
#include "scene.hpp"
#include "frame_gpu.hpp"
#include "builtin.hpp"
#include "home_pause.hpp"
#include <atomic>
#include <cstdio>
#include <utility>
#include <string>

namespace xc::ps5 {
inline std::atomic<uint64_t> render_extent{};
inline void note_render(int w,int h) {
    if (w>0 && h>0 && w<=16384 && h<=16384) {
        const auto size=(uint64_t(w)<<32)|uint32_t(h);
        const auto old=render_extent.exchange(size,std::memory_order_relaxed);
        if (old && old!=size) scene_cut();
    }
}

struct TurnStats {
    unsigned valid{},turns{},holds{},gap_us{},cuts{};
    double vertical{};
    // 用窗口平均的观察方向垂直分量估计倾角。无有效视图时不可当成平视。
    double tilt() const {
        return valid ? std::asin(std::min(1.0,vertical/valid))*57.29577951308232 : -1.0;
    }
};
struct Monitor {
    TurnStats turning{},camera{};
    bool guard{};
    unsigned protected_hits{},outside_hits{},unknown_hits{};
    // 记录被补帧器选中的真实帧间隔，不把它当作显示器实际翻转间隔。
    struct PairStats {
        uint64_t split_us{},plain_us{};
        unsigned split{},plain{},consecutive{};
    } interval{},pairs{};
    bool last_split{};
    uint64_t last_turn{};
    unsigned pending_holds{};
    void view(uint64_t ns,const Camera& v,bool usable) {
        if (!usable || !v.valid || v.cut || ns<=last_turn || ns-last_turn>100000000) {
            last_turn=0;
            pending_holds=0;
        }
        if (!usable || !v.valid) return;
        ++turning.valid;
        turning.vertical+=std::abs(v.y);
        if (v.cut) ++turning.cuts;
        if (!v.turned) {
            if (last_turn) ++pending_holds;
            return;
        }
        ++turning.turns;
        // 仅统计两次相邻转动间夹着的静止帧，长时间停下观察不计为卡顿。
        if (last_turn) {
            turning.holds+=pending_holds;
            unsigned gap=unsigned((ns-last_turn)/1000);
            if (gap>turning.gap_us) turning.gap_us=gap;
        }
        pending_holds=0;
        last_turn=ns;
    }
    FrameTimes times;
    // 仅在有人读取时排序，详细帧率显示跟随每秒的 FPS 窗口更新。
    // 日志线程使用自己的快照，不跨线程修改同一份采样。
    mutable Summary summary{};
    mutable bool summarized=false;
    const Summary& timing() const {
        if (!summarized) {
            summary=times.summarize();
            summarized=true;
        }
        return summary;
    }
    GpuWindow whole_gpu{};
    using Phases=std::array<double,17>;
    Phases previous{},ms{};
    bool primed{};
    unsigned count{},no_image{},busy{},cuts{},missed{},limited{},resets{};
    void phases(Phases totals) {
        for (size_t i=0;i<ms.size();i++)
            ms[i]=primed && count && totals[i]>=previous[i] ? (totals[i]-previous[i])/count : 0;
        previous=totals;
        primed=true;
    }
    uint64_t span{},last{};
    uint64_t home_epoch=home.seq.load();
    unsigned bases{},extras{},repeats{},skips{},queued{},deferred{};
    double real{},gen{},rep{},out{},present_ms{},fg_ms{},hz{};
    uint32_t width{},height{},source_w{},source_h{};
    bool paused{},logging{};
    const char* reason="关闭";
    uint64_t gpu_stamp{};
    void clear_history() { frame_gpu.reset(); last=0; times={}; summarized=false; gpu_stamp=0; fg_ms=0; last_turn=0; pending_holds=0; last_split=false; interval={}; }
    void gpu_sample(uint64_t now,bool valid,uint64_t elapsed) {
        if (valid) { fg_ms=elapsed/1e6; gpu_stamp=now; }
        else if (!gpu_stamp || now<gpu_stamp || now-gpu_stamp>=500000000) { fg_ms=0; gpu_stamp=0; }
    }
    bool sample(uint64_t ns,bool accepted,bool inserted,bool repeated,bool skipped) {
        // 由送显线程自己丢弃跨主画面的窗口，主线程不直接改动统计容器。
        const auto epoch=home.seq.load();
        if (epoch!=home_epoch) {
            home_epoch=epoch;
            clear_history();
            span=bases=extras=repeats=skips=0;
            no_image=busy=cuts=0;
            primed=false;
            turning={};
        }
        if ((epoch&1) || home.paused.load()) return false;
        if (!span) { span=ns; last=accepted && !repeated ? ns : 0; return false; }
        if (accepted) ++(repeated ? repeats : bases);
        if (inserted) ++extras;
        if (skipped) ++skips;
        if (accepted && !repeated) {
            if (last && ns>last) {
                times.push(ns-last);
                if (logging && inserted) {
                    interval.split_us+=(ns-last)/1000;
                    ++interval.split;
                    if (last_split) ++interval.consecutive;
                } else if (logging) {
                    interval.plain_us+=(ns-last)/1000;
                    ++interval.plain;
                }
            }
            last=ns;
        }
        last_split=logging && accepted && !repeated && inserted;
        if (ns<span || ns-span<1000000000ull) return false;
        summarized=false;
        if (!logging) primed=false;
        const double factor=1e9/double(ns-span);
        real=bases*factor;
        gen=extras*factor;
        rep=repeats*factor;
        out=(bases+extras+repeats)*factor;
        deferred=skips;
        count=bases;
        missed=std::exchange(no_image,0u);
        limited=std::exchange(busy,0u);
        resets=std::exchange(cuts,0u);
        camera=std::exchange(turning,TurnStats{});
        if (logging) {
            const auto& s=xc::builtin::session;
            guard=s.protect.load();
            protected_hits=s.protected_hits.load();
            outside_hits=s.outside_hits.load();
            unknown_hits=s.unknown_hits.load();
        }
        pairs=std::exchange(interval,PairStats{});
        span=ns;
        bases=extras=repeats=skips=0;
        return true;
    }
    bool report(const char* path,int method,const char* cache,long limit=512*1024,uint64_t dims=render_extent.load()) const {
        if (!logging || !path || limit<256) return false;
        const auto& summary=timing();
        // 仅写每秒汇总。每份最多约 512 KiB，保留前一份。
        FILE* file=std::fopen(path,"ab");
        if (!file) return false;
        if (std::fseek(file,0,SEEK_END) || std::ftell(file)<0) { std::fclose(file); return false; }
        if (std::ftell(file)>=limit) {
            std::fclose(file);
            if (std::rename(path,(std::string(path)+".prev").c_str())) return false;
            file=std::fopen(path,"ab");
            if (!file) return false;
        }
        int bytes=std::fprintf(file,
            "t=%.3f mode=%d hz=%.2f render=%ux%u source=%ux%u out=%ux%u real=%.1f gen=%.1f rep=%.1f total=%.1f "
            "p99_us=%u present_gpu_ms=%.2f fg_gpu_ms=%.2f queued=%u deferred=%u cache=%s fg=%s "
            "p50_us=%u p95_us=%u over=%u samples=%u low1=%.1f no_image=%u busy=%u reset=%u "
            "avg_ms replay=%.2f fence=%.2f submit=%.2f upload=%.2f pipeline=%.2f lock=%.2f "
            "limit=%.2f acquire=%.2f pressure=%.2f sync=%.2f "
            "sleep_ms=%.3f wait_sync_ms=%.3f arbitrate_ms=%.3f process_key_ms=%.3f address_ms=%.3f "
            "guest_wait_ms=%.3f idle_ms=%.3f gpu_frame_ms=%.3f gpu_max_ms=%.3f gpu_n=%u "
            "cam_valid=%u cam_turn=%u cam_hold=%u cam_max_us=%u cam_cut=%u "
            "split_us=%u plain_us=%u consecutive=%u guard=%u protected=%u outside=%u unknown=%u cam_tilt_deg=%.1f\n",
            span/1e9,method,hz,unsigned(dims>>32),unsigned(dims),source_w,source_h,width,height,
            real,gen,rep,out,summary.p99_us,present_ms,fg_ms,queued,deferred,cache,reason,
            summary.median_us,summary.p95_us,summary.over_budget,summary.samples,summary.low_fps,
            missed,limited,resets,ms[0],ms[1],ms[2],ms[3],ms[4],ms[5],ms[6],ms[7],ms[8],ms[9],
            ms[10],ms[11],ms[12],ms[13],ms[14],ms[15],ms[16],
            whole_gpu.mean(),whole_gpu.samples?whole_gpu.peak:-1.,whole_gpu.samples,
            camera.valid,camera.turns,camera.holds,camera.gap_us,camera.cuts,
            pairs.split ? unsigned(pairs.split_us/pairs.split) : 0,
            pairs.plain ? unsigned(pairs.plain_us/pairs.plain) : 0,pairs.consecutive,
            unsigned(guard),protected_hits,outside_hits,unknown_hits,camera.tilt());
        return std::fclose(file)==0 && bytes>0;
    }
};
inline Monitor monitor;
inline std::atomic<const char*> cache_status{"未加载"};
}
