// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "target.hpp"
#include <xc/runtime.hpp>
#include <pthread.h>
#include <chrono>
#include <thread>

extern "C" {
int sceAudioOutInit();
int sceAudioOutOpen(int,int,int,unsigned,unsigned,unsigned);
int sceAudioOutOutput(int,const void*);
int sceAudioOutClose(int);
int scePadSetVibrationMode(int,int);
}

namespace xc::ps5 {
// 调用者串行化端口生命周期，音频线程只读取原子快照。
class PadAudio {
    int port=-1, pad=-1;
    bool fp{}, running{}, fallback{};
    pthread_t thread{};
    std::atomic<bool> stop{}, failed{};
    std::atomic<unsigned> levels{};
    std::atomic<uint64_t> deadline{};
    static uint64_t now() {
        using namespace std::chrono;
        return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
    }
    void stream() {
        Haptics synth;
        int16_t pcm[512];
        float f[512];
        unsigned errors=0;
        while (!stop.load()) {
            auto v=now()<deadline.load()?levels.load():0u;
            synth.render({(v&255)/255.f,low_hz.load()},{(v>>8)/255.f,high_hz.load()},100,pcm);
            if (fp) for (unsigned i=0;i<512;i++) f[i]=pcm[i]/32768.f;
            if (sceAudioOutOutput(port,fp?static_cast<void*>(f):pcm)>=0) errors=0;
            else if (++errors>=8) { failed=true; break; }
            else std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
    }
    void open(int uid,int handle) {
        pad=handle;
        int rc=sceAudioOutInit();
        if (rc<0 && unsigned(rc)!=0x8026000eu) return;
        port=sceAudioOutOpen(uid,10,0,256,48000,1);
        fp=port<0;
        if (fp) port=sceAudioOutOpen(uid,10,0,256,48000,4);
        if (port<0 || scePadSetVibrationMode(handle,1)) return;
        stop=failed=false;
        running=pthread_create(&thread,nullptr,[](void* p)->void* {
            static_cast<PadAudio*>(p)->stream();
            return nullptr;
        },this)==0;
    }
public:
    ~PadAudio() { close(); }
    void close() {
        stop=true;
        if (running) pthread_join(thread,nullptr);
        if (port>=0) sceAudioOutClose(port);
        if (pad>=0) scePadSetVibrationMode(pad,2);
        port=pad=-1;
        levels=0;
        running=fallback=false;
    }
    bool send(int uid,int handle,Motors next) {
        if (fallback) return false;
        if (!running && next==Motors{}) return false;
        levels=unsigned(next.low)|(unsigned(next.high)<<8);
        deadline=now()+160;
        if (!running) open(uid,handle);
        if (running && !failed) return true;
        close();
        fallback=true;
        return false;
    }
};
}
