// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "options.hpp"
#include "package.hpp"
#include "render_budget.hpp"
#include "dynamic_resolution.hpp"
#include "movie_budget.hpp"
#include "motion_plan.hpp"
#include "filter.hpp"
#include "guide_state.hpp"
#include "nxrt/platform.h"
#include "nxrt/config.h"
#include "nxrt/gauge.h"
#include "nxrt/log.h"
#include <chrono>
#include <mutex>
#include <future>
#include <cstdio>
#include <cstring>

extern "C" const char* xc3n2_ps5_writable_root(void);

namespace xc::ps5 {
inline std::string model_path(int mode) {
    return std::string(xc3n2_ps5_writable_root()) + (mode==1?"/network.fgw":"/lsfg_spirv.cache");
}
inline long model_bytes(const char* path) {
    FILE* f=std::fopen(path,"rb");
    if (!f) return -1;
    const long bytes=std::fseek(f,0,SEEK_END)==0 ? std::ftell(f) : -1;
    std::fclose(f);
    return bytes;
}
inline uint64_t now() {
    using namespace std::chrono;
    return duration_cast<nanoseconds>(steady_clock::now().time_since_epoch()).count();
}

class Present {
    bool fifo_ready=false;
    Filter filter;
    std::future<bool> loading;
    uint64_t retry_at{};
    uint64_t disabled_at{};
    MovieBudget movie_budget;
    int rejected{};
    void failed() {
        status=filter.result()==VK_ERROR_OUT_OF_DEVICE_MEMORY?"显存不足，未启用":"加载失败，请检查模型和显存";
        retry_at=0;
    }
    History history;
    Camera camera;
    Settings active{};
    bool ready{},pending{};
    uint64_t start{};
    bool skipped{},pair_slot[3]{};
    uint64_t pair_start{},pair_wait{};
    unsigned slot_index{};
    VkSemaphore acquire[3]{};

    static bool capable(VkPhysicalDevice gpu,VkFormat format) {
        if (format!=VK_FORMAT_B8G8R8A8_UNORM && format!=VK_FORMAT_R8G8B8A8_UNORM) return false;
        constexpr auto bits=VK_FORMAT_FEATURE_BLIT_SRC_BIT | VK_FORMAT_FEATURE_BLIT_DST_BIT |
                            VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT;
        VkFormatProperties p{};
        vkGetPhysicalDeviceFormatProperties(gpu,format,&p);
        if ((p.optimalTilingFeatures & bits)!=bits) return false;
        vkGetPhysicalDeviceFormatProperties(gpu,VK_FORMAT_R8G8B8A8_UNORM,&p);
        constexpr auto all=bits|VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT|VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT;
        return (p.optimalTilingFeatures & all)==all;
    }
public:
#ifdef XC_DEVTOOLS
    // 测试记录从本次生成决策取值，不能从下一帧或每秒累计值倒推。
    uint32_t turn_detail{};
#endif
    VkSemaphore wait{},signal{};
    uint32_t index{};
    bool sent{},base{};
    void observe(const float* vp) {
        if (camera.jump(vp)) scene_cut();
    }
    void reset(VkDevice dev) {
        frame_guide={};
        fifo_stamp=0;
        motion_period=0;
        image_wait_us=-1;
        fifo_ready=false;
        want_scene=false;
        monitor.clear_history();
        history.pause();
        if (loading.valid()) loading.wait();
        loading={};
        camera={};
        retry_at=0;
        disabled_at=0;
        rejected=running_method=0;
        filter.close();
        for(auto& a:acquire) {
            if (a) vkDestroySemaphore(dev,a,nullptr);
            a=VK_NULL_HANDLE;
        }
        active={};
        for(auto& slot:pair_slot) slot=false;
        pending=ready=false;
        status="关闭";
    }
    template<class Renderer> void begin(Renderer& r,VkCommandBuffer cb,VkImage image) {
        const auto guide=frame_guide.take();
        sent=base=false;
        wait=signal=VK_NULL_HANDLE;
        start=now();
#ifdef XC_DEVTOOLS
        turn_detail=0;
#endif
        skipped=false;
        pair_start=pair_wait=0;
        slot_index=r.cur_slot;
        monitor.queued=0;
        monitor.hz=nxrt::platform::display_refresh_hz();
        fifo_ready=fifo_output(monitor.hz,r.active==decltype(r.active)::Fifo,!method || adaptive);
        monitor.present_ms=r.st.gpu_ms_avg;
        monitor.width=r.extent.width;
        monitor.height=r.extent.height;
        if (r.headless || r.dev->device_lost() || xc::pack::preparing.load()) return;
#ifdef XC_DEVTOOLS
        // 仅隔离测试使用。沿用菜单切换路径，保持正式配置不变。
        static const bool test_switch=nxrt::config_get_bool("ps5","bench_enabled",false) &&
            nxrt::config_get_bool("ps5","bench_switch_fg",false);
        if (test_switch) {
            static unsigned calls=0;
            static const int initial=method;
            if (calls<3300) {
                if (++calls==2280) method=initial==2?1:2;
                if (calls==3300) method=initial;
            }
        }
#endif
        static bool checked_models=false;
        if (!checked_models && monitor.logging) {
            checked_models=true;
            for (int m : {1,2}) {
                const auto path=model_path(m);
                NXLOG_I("xc2.fg","model=%d relative=%ld root=%ld",m,
                    model_bytes(path.c_str()+path.rfind('/')+1),model_bytes(path.c_str()));
            }
        }
        Size size{r.extent.width,r.extent.height};
        // 按固定显示尺寸分配。游戏内部缩放、换装与菜单不会重建资源。
        Size work=size.w>2560 && size.w*9==size.h*16 ? Size{2560,1440} : size;
        Settings next{Method(method),adaptive ? Mode::adaptive : Mode::double_rate,work,target_rate(monitor.hz),low_latency};
        if (method==0) next={};
        if (loading.valid()) {
            if (loading.wait_for(std::chrono::seconds(0))!=std::future_status::ready) return;
            ready=loading.get();
            if (!ready) failed();
        }
        // 解码线程只发布会话状态。等待异步初始化结束后由渲染线程安全归还插帧资源。
        const bool held=movie_budget.held;
        if (movie_budget.hold(start,large_movies.load(std::memory_order_relaxed)!=0,movie_available)) {
            if (ready || active!=Settings{} || retry_at) {
                std::lock_guard lock(r.dev->queue_mutex());
                if (ready && vkDeviceWaitIdle(r.vk())!=VK_SUCCESS) return;
                reset(r.vk());
                monitor.fg_ms=0;
                NXLOG_I("xc2.fg","movie memory released, range_mib=%llu mode=%d",
                    (unsigned long long)(movie_budget.available>>20),int(method));
            }
            status=method?"过场预留":"关闭";
            return;
        }
        if (held) {
            status="关闭";
            if (method) NXLOG_I("xc2.fg","movie memory restored, requested mode=%d",int(method));
        }
        // 关闭立即停止生成。短暂切到关闭再换算法时保留资源，长时间关闭仍归还显存。
        if (ready && !method) {
            if (!disabled_at) disabled_at=start;
            running_method=rejected=0;
            status="关闭";
            want_scene=false;
            history.pause();
            if (start-disabled_at<15000000000ull) return;
        } else disabled_at=0;
        if (method!=rejected) rejected=0;
        if (ready && method && active.method!=next.method && active.workspace==next.workspace) {
            if (!rejected) {
                std::lock_guard lock(r.dev->queue_mutex());
                if (vkDeviceWaitIdle(r.vk())!=VK_SUCCESS) return;
                if (filter.change(next,model_path(method).c_str())) {
                    active=next;
                    history.pause();
                    monitor.clear_history();
                    monitor.fg_ms=0;
                } else rejected=method;
                NXLOG_I("xc2.fg","switch request=%d active=%d shared=1 %s",method,int(active.method),
                    rejected?generator_diagnostic():"ready");
            }
            if (rejected) next.method=active.method;
        }
        if (ready && active!=next && retime(next)) {
            active=next;
            history.pause();
        }
        if (active!=next || (retry_at && start>=retry_at)) {
            std::lock_guard lock(r.dev->queue_mutex());
            if (ready) vkDeviceWaitIdle(r.vk());
            reset(r.vk());
            active=next;
            monitor.fg_ms=0;
            if (!method) return;
            if (!r.fg_supported || r.slots.size()>3 || r.targets.size()<=r.fg_min ||
                !capable(r.dev->physical(),r.format)) {
                status="需要 SDR 和空闲交换链图像";
                return;
            }
            if (method==2 && !lsfg_enabled) { status="设备不支持 LSFG"; return; }
            const auto file=model_path(method);
            VkSemaphoreCreateInfo ci{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
            for(auto& a:acquire) if (vkCreateSemaphore(r.vk(),&ci,nullptr,&a)!=VK_SUCCESS) {
                reset(r.vk());
                active=next;
                status="信号量分配失败";
                retry_at=now()+5000000000ull;
                return;
            }
            status="正在加载";
            try {
                loading=std::async(std::launch::async,
                    [this,gpu=r.dev->physical(),device=r.vk(),next,lsfg=bool(lsfg_enabled),file,size,direct=r.fg_sampled] {
                        const long bytes=model_bytes(file.c_str());
                        if (bytes<=0) {
                            NXLOG_W("xc2.fg","resource unavailable: %s",file.c_str());
                            return false;
                        }
                        const bool ok=filter.open(gpu,device,next,lsfg,file.c_str(),size,direct);
                        NXLOG_I("xc2.fg","init=%s mode=%d bytes=%ld stage=%s result=%d %s",
                            ok?"ready":"failed",int(next.method),bytes,filter.stage(),filter.result(),
                            !std::strcmp(filter.stage(),"backend") ? generator_diagnostic() : "");
                        return ok;
                    });
            } catch (...) { failed(); }
            return;
        }
        if (!ready) return;
        running_method=int(active.method);
        uint64_t gpu_ns{};
        bool measured=gpu_time(r.cur_slot,gpu_ns);
        monitor.gpu_sample(start,measured,gpu_ns);
        bool pause=ui_paused || game_paused.load() || home.paused.load();
        if (pause!=monitor.paused) { monitor.paused=pause; monitor.clear_history(); }
        // 读条与标题之间只有黑底和加载图标。保留游戏实际提交的画面，
        // 不把这一段送进插帧历史，第一幅有效视图按已有的切镜逻辑重新起步。
        if (!camera.seen_view) {
            want_scene=false;
            history.pause();
            return;
        }
        // 原生剧情字幕在最后的界面通道绘制，演出期间始终采集游戏的完整合成图。
        const bool separate=separate_hud(split_hud,pause,in_event.load());
        want_scene=separate;
        if (pause) {
            history.pause();
            status="菜单暂停";
            return;
        }
        auto clean=separate && scene_cmd==cb && scene_extent.width==size.w &&
                   scene_extent.height==size.h ? scene : VK_NULL_HANDLE;
        status=clean?"界面分离":separate?"整帧回退":"整帧";
        auto dims=render_extent.load();
        Size source{uint32_t(dims>>32),uint32_t(dims)};
        if (!source.valid()) source=size;
        uint64_t window=(uint64_t(monitor.source_w)<<32)|monitor.source_h;
        bool cut=repeat || history.update(clean!=VK_NULL_HANDLE,window,dims);
        frame_guide.wanted=camera.valid && !in_event.load() && !repeat;
        const auto usable=frame_guide.wanted && camera.turned && !cut ? guide : VK_NULL_HANDLE;
        if (repeat) history.pause();
        unsigned queued=0;
        bool paired=false;
        pair_slot[slot_index]=false;
        for(unsigned i=0;i<r.slots.size();i++) {
            if (i==slot_index) continue;
            if (vkGetFenceStatus(r.vk(),r.slots[i].fence)==VK_NOT_READY) {
                ++queued;
                paired |= pair_slot[i];
            } else pair_slot[i]=false;
        }
        monitor.queued=queued;
        // 已暂停、重复、刚切换视图或尚未具备生成条件时，沿用普通调度。
        const unsigned span=fifo_ready && active.mode==Mode::adaptive && !cut && camera.valid &&
                            !in_event.load() ? rendering_span : 0;
#ifdef XC_DEVTOOLS
        turn_detail=span | (queued<<5) | (unsigned(paired)<<7);
#endif
        auto before=stats();
        pending=true;
        auto reserve=[&] {
            auto a=acquire[r.cur_slot];
            const auto request=span==2 ? now() : 0;
            // 只有已经按两个刷新周期推进的视图才等空闲图像。此时尚未持有提交锁。
            // 最多请求一个刷新周期，不循环等待。失败时仍然提交真实图像。
            const uint64_t timeout=span==2 ? uint64_t(fg_output_period(monitor.hz)) : 0;
            VkResult v=vkAcquireNextImageKHR(r.vk(),r.swapchain,timeout,a,VK_NULL_HANDLE,&index);
            if (span==2) {
                const auto waited=std::min<uint64_t>(20000,(now()-request)/1000);
                image_wait_us.store(int(waited),std::memory_order_relaxed);
#ifdef XC_DEVTOOLS
                turn_detail|=uint32_t(waited)<<8;
#endif
            }
#ifdef XC_DEVTOOLS
            if (v==VK_NOT_READY || v==VK_TIMEOUT) turn_detail|=4;
#endif
            skipped=true;
            if (v==VK_NOT_READY || v==VK_TIMEOUT) { ++monitor.no_image; status="暂无空闲图像"; return false; }
            if (v!=VK_SUCCESS) r.dirty=true;
            if (!accepted(v)) { r.dev->note_device_lost(v,"framegen acquire"); return false; }
            skipped=false;
            wait=a;
            signal=r.targets[index].render_done;
            return true;
        };
        if (!filter.capture(cb,r.cur_slot,image,size,{start,source,queued,paired,cut,repeat,span,camera.turned},
                VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,clean,
                [](void* p){return (*static_cast<decltype(reserve)*>(p))();},&reserve,
                clean ? scene_view : VK_NULL_HANDLE,r.fg_sampled ? r.targets[r.cur_image].view : VK_NULL_HANDLE,
                usable)) {
            if (stats().deferred>before.deferred) { skipped=true; ++monitor.busy; }
            if (stats().resets>before.resets) ++monitor.cuts;
#ifdef XC_DEVTOOLS
            if (stats().deferred>before.deferred) turn_detail|=8;
            if (stats().resets>before.resets) turn_detail|=16;
#endif
            return;
        }
        if (usable) {
            static unsigned used=0;
            if (used++%900==0) NXLOG_I("xc2.fg","motion guide used=%u split=%d",used,int(clean!=VK_NULL_HANDLE));
        }
        if (clean && size!=work && scene_view && r.fg_sampled) {
            static bool logged=false;
            if (!logged) {
                NXLOG_I("xc2.fg","direct HUD %ux%u slot=%u",size.w,size.h,slot_index);
                logged=true;
            }
        }
        filter.output(cb,r.targets[index].image,size);
    }
    template<class Renderer> void present(Renderer& r) {
        if (!signal) return;
        VkPresentInfoKHR p{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR,nullptr,1,&signal,1,&r.swapchain,&index,nullptr};
        pair_start=now();
        VkResult result=vkQueuePresentKHR(r.dev->queue(),&p);
        sent=accepted(result);
        if (sent) pair_wait=now()-pair_start;
        if (sent) ++r.st.presents;
        if (result!=VK_SUCCESS) r.dirty=true;
        if (!sent) r.dev->note_device_lost(result,"framegen present");
    }
    void pair_done() {
        if (sent) {
            pair_slot[slot_index]=true;
        }
    }
    void end() {
        if (xc::pack::preparing.load()) return;
        const bool synced=fifo_ready && base && !repeat;
        fifo_stamp.store(synced ? now() : 0,std::memory_order_relaxed);
        const bool adaptive_view=synced && pending && camera.valid && !in_event.load() &&
                                 active.mode==Mode::adaptive && active.method!=Method::off;
        motion_period.store(adaptive_view ? fg_output_period(monitor.hz) : 0,std::memory_order_relaxed);
        if (pending) {
            finish(base,sent,pair_wait);
            pending=false;
        }
        if (rejected) status="切换失败，沿用原算法";
        monitor.reason=status;
        if (base && !repeat) {
            const bool playable=camera.valid && !camera.cut && !ui_paused && !game_paused &&
                !in_event && !home.paused && (active.method==Method::off || active.mode==Mode::adaptive);
            dynamic_resolution.after_present=!ui_paused && !home.paused && !in_event;
            if (dynamic_resolution.pending.load()<0)
                dynamic_resolution.frame(start,playable,render_extent.load(std::memory_order_relaxed));
        }
        if (monitor.logging)
            monitor.view(start,camera,base && !repeat && !ui_paused && !game_paused.load());
        bool sample=monitor.sample(start,base,sent,repeat,skipped || (signal && !sent));
        if (sample) monitor.whole_gpu=frame_gpu.take();
        if (sample && monitor.logging) {
            using namespace nxrt;
            auto phase=hitch_phase_total_ms;
            monitor.phases({phase(kHpRenderReplay),phase(kHpRenderGpuWait),phase(kHpRenderSubmit),
                phase(kHpRenderUpload),phase(kHpRenderPipeline),phase(kHpRenderLockWait),
                phase(kHpRenderLimiter),phase(kHpRenderAcquire),phase(kHpGameBackpressure),phase(kHpGameSyncWait),
                phase(kHpSleep),phase(kHpWaitSync),phase(kHpArbitrate),phase(kHpProcessKey),
                phase(kHpAddress),phase(kHpGameWait),phase(kHpRenderIdle)});
            // 与启动日志使用同一目录，不依赖应用当前工作目录。
            static const auto path=std::string(xc3n2_ps5_writable_root())+"/logs/xc2-performance.log";
            // 为每次启动提供带相对时间的短记录，避免把前一次运行的样本混入对比。
            static unsigned startup_samples=0;
            if (startup_samples<90) {
                ++startup_samples;
                const auto dims=render_extent.load();
                NXLOG_I("xc2.perf","render=%ux%u out=%ux%u mode=%d real=%.2f gen=%.2f rep=%.2f total=%.2f p95_us=%u margin_us=%d",
                    unsigned(dims>>32),unsigned(dims),monitor.width,monitor.height,running_method,
                    monitor.real,monitor.gen,monitor.rep,monitor.out,monitor.timing().p95_us,
                    int(render_margin_s.load(std::memory_order_relaxed)*1000000+0.5f));
            }
            reporter.push(monitor,running_method,cache_status.load(),path.c_str(),&nxrt::log_flush);
        }
        repeat=false;
        scene=VK_NULL_HANDLE;
        scene_view=VK_NULL_HANDLE;
        scene_cmd=VK_NULL_HANDLE;
        ui_paused=false;
    }
};
}
