// SPDX-License-Identifier: GPL-3.0-or-later
#include "../engine/pad_audio.hpp"
#include <cassert>
using namespace xc::ps5;
static int opens,closed,mode;
static std::atomic<int> blocks;
static std::atomic<bool> bad;
int sceAudioOutInit(){return 0;}
int sceAudioOutOpen(int,int t,int,unsigned n,unsigned r,unsigned fmt) {
    ++opens;
    assert(t==10 && n==256 && r==48000);
    return fmt==4?7:-1;
}
int sceAudioOutOutput(int p,const void* samples) {
    assert(p==7 && samples);
    if (bad) return -1;
    auto f=static_cast<const float*>(samples);
    if (f[120]!=0 || f[121]!=0) ++blocks;
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
    return 0;
}
int sceAudioOutClose(int){++closed;return 0;}
int scePadSetVibrationMode(int,int m){mode=m;return 0;}
int main() {
    PadAudio p;
    assert(!p.send(1,2,{}) && opens==0);
    assert(p.send(1,2,{255,128}) && mode==1);
    for (int i=0;i<200 && !blocks;i++) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    assert(blocks>0);
    bad=true;
    for (int i=0;i<200 && p.send(1,2,{100,100});i++) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    assert(!p.send(1,2,{80,10}) && opens==2 && closed==1 && mode==2);
    p.close();
    bad=false;
    assert(p.send(1,2,{20,20}) && opens==4 && mode==1);
    p.close();
    assert(closed==2 && mode==2);
}
