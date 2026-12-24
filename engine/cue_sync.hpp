// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
namespace xc::ps5 {
// 语音启动与字幕队列是同一线程内的同步调用。只认本次调用期间的即时播放。
struct CueSync {
    bool listening{},started{},sending{},posted{};
    void begin(bool event) {
        listening=event && !sending;
        started=false;
    }
    void play(uint64_t handle) {
        if (listening && handle!=UINT64_MAX) started=true;
    }
    bool ready(uint32_t flags,uint32_t delay) {
        const bool voice=listening && started;
        listening=false;
        // 原生事件字幕、语音、活动、尚未提交。保留脚本延迟，接受正负零。
        return voice && (flags&0x185)==0x85 && !(delay&0x7fffffff);
    }
    void submit() { sending=true; posted=false; }
    void note_post() { if (sending) posted=true; }
    bool finish() {
        const bool handled=sending && posted;
        sending=posted=false;
        return handled;
    }
};
}
