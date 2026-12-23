// SPDX-License-Identifier: GPL-3.0-or-later
#include <xc/generator.hpp>
#include "lsfg/runtime.h"
#include <cstdio>
#include <cstdarg>
#include <cstring>

FgVk xc_fg_vk{};
namespace {
xc::Pacer pacer;
xc::Settings active{};
xc::Target target{};
char path[512]{};
char loaded[3][512]{};
char diagnostic[768]{};
int last = -1;
bool in_frame{}, made{};
// 初始化失败时没有任何提交，后台线程不可等待渲染队列。
bool recorded{};
void idle() { if (recorded) vkDeviceWaitIdle(xc_fg_vk.dev); }
}

extern "C" bool xc_resource(const char*, const char*, char* out, size_t cap) {
    if (!path[0] || strlen(path)>=cap) return false;
    strcpy(out,path);
    return true;
}
extern "C" void xc_fg_log(const char* fmt, ...) {
    va_list ap;
    va_start(ap,fmt);
    std::vsnprintf(diagnostic,sizeof diagnostic,fmt,ap);
    va_end(ap);
    std::fputs(diagnostic,stderr);
    diagnostic[std::strcspn(diagnostic,"\r\n")]=0;
}

namespace xc {
const char* generator_diagnostic() { return diagnostic; }
void shutdown() {
    xc_mihawk_release();
    xc_lsfg_release();
    recorded=false;
    target = {};
    active = {};
    xc_fg_vk = {};
    xc_lsfg_supported = false;
    path[0] = 0;
    std::memset(loaded,0,sizeof loaded);
    last = -1;
    in_frame = made = false;
    pacer = {};
}

bool configure(const Target& t, Settings s, const char* file) {
    diagnostic[0]=0;
    if (in_frame) return false;
    if (s.method == Method::off) { shutdown(); return true; }
    if (!file || !*file || strlen(file)>=sizeof path || !t.device || !t.gpu ||
        !s.workspace.valid() || s.workspace.w>8192 || s.workspace.h>8192 ||
        !t.previous.image || !t.previous.view || !t.next.image || !t.next.view ||
        !t.output.image || !t.output.view || t.previous.image==t.next.image ||
        t.output.image==t.previous.image || t.output.image==t.next.image ||
        t.previous.view==t.next.view || t.output.view==t.previous.view || t.output.view==t.next.view) {
        shutdown();
        return false;
    }
    if (target == t && active.method == s.method && active.workspace == s.workspace &&
        strcmp(path,file)==0) {
        active=s;
        return pacer.configure(s);
    }
    shutdown();
    target=t;
    strcpy(path,file);
    xc_fg_vk={t.gpu,t.device,idle};
    xc_lsfg_supported=t.lsfg_enabled;
    auto [w,h]=s.workspace;
    bool ok = s.method == Method::mihawk ? xc_mihawk_backend.ready(w,h,3) :
        s.method == Method::lsfg && xc_lsfg_ready(w,h,t.previous.image,t.previous.view,
            t.next.image,t.next.view,t.output.image,t.output.view);
    if (!ok) { shutdown(); return false; }
    strcpy(loaded[int(s.method)],file);
    active=s;
    return pacer.configure(s);
}

bool switch_backend(Settings next,const char* file) {
    diagnostic[0]=0;
    if (in_frame || active.method==Method::off || active.workspace!=next.workspace ||
        (next.method!=Method::lsfg && next.method!=Method::mihawk) ||
        (next.method==Method::lsfg && !target.lsfg_enabled) ||
        !file || !*file || strlen(file)>=sizeof path) return false;
    auto& cached=loaded[int(next.method)];
    if (*cached && strcmp(cached,file)!=0) return false;
    if (!*cached) {
        // 两个后端各自拥有内部资源。创建另一后端时不触碰已有的图像和上下文。
        strcpy(path,file);
        auto [w,h]=next.workspace;
        bool ok=next.method==Method::mihawk ? xc_mihawk_backend.ready(w,h,3) :
            xc_lsfg_ready(w,h,target.previous.image,target.previous.view,target.next.image,
                          target.next.view,target.output.image,target.output.view);
        if (!ok) {
            strcpy(path,loaded[int(active.method)]);
            return false;
        }
        strcpy(cached,file);
    }
    strcpy(path,cached);
    last=-1;
    active=next;
    pacer.invalidate();
    return pacer.configure(next);
}

bool retime(Settings next) {
    if (in_frame || next.method==Method::off || next.method!=active.method ||
        next.workspace!=active.workspace || !pacer.configure(next)) return false;
    active=next;
    return true;
}

bool record(VkCommandBuffer cb, unsigned slot, unsigned current, Sample sample, Reserve reserve, void* arg) {
    if (in_frame) return false;
    if (last == static_cast<int>(current)) sample.cut=true;
    if (!cb || slot>=3 || current>1) sample.source={};
    Decision d;
    if (!pacer.begin(sample,d)) return false;
    in_frame=true;
    made=false;
    last=d.capture ? static_cast<int>(current) : -1;
    if (!d.capture) return false;
    recorded=true;
    // 预热只写历史。额外图像不可用时跳过昂贵的生成，不打断历史更新。
    if (d.generate && reserve && (active.method!=Method::lsfg || xc_lsfg_warm(current,d.reset))
        && !reserve(arg)) d.generate=false;
    if (active.method==Method::lsfg) {
        made=xc_lsfg_record(cb,slot,current,d.reset,d.generate);
    } else if (active.method==Method::mihawk && d.generate) {
        auto a=target.previous.view, b=target.next.view;
        xc_mihawk_backend.record(cb,slot,current?a:b,current?b:a,target.output.view);
        made=true;
    }
    return made;
}

bool finish(bool accepted,bool generated,uint64_t wait) {
    if (!in_frame || (generated && !made)) return false;
    if (!pacer.finish(accepted,generated,wait)) return false;
    in_frame=false;
    if (!accepted) last=-1;
    return true;
}

bool gpu_time(unsigned slot,uint64_t& ns) {
    if (slot>=3) return false;
    if (active.method==Method::lsfg) return xc_lsfg_gpu_ns(slot,&ns);
    return active.method==Method::mihawk && xc_mihawk_backend.gpu_ns(slot,&ns);
}

Counts stats() { return pacer.stats(); }
} // namespace xc
