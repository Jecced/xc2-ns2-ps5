// SPDX-License-Identifier: GPL-3.0-or-later
#include "../engine/native_pair.hpp"
#include <cassert>
#include <stdexcept>
using namespace xc::boot;

struct NoThread {
    template<class T> std::thread operator()(T) const {throw std::runtime_error("no worker");}
};

template<class T>
void wait_until(T& value) {
    auto limit=std::chrono::steady_clock::now()+std::chrono::seconds(5);
    while(!value && std::chrono::steady_clock::now()<limit) std::this_thread::yield();
    assert(value);
}

int main() {
    // 校验前禁止读取。程序准备未完成时着色器必须可以开始。
    for(int k=0;k<32;++k) {
        std::atomic<bool> ready{},second{};
        std::atomic<unsigned> stop{},runs{};
        unsigned value=0;
        auto work=[&](unsigned i) {
            ++runs;
            if(!i) {
                value=42;
                ready=true;
                wait_until(second);
            } else {
                assert(ready && value==42);
                second=true;
            }
            return true;
        };
        assert(!prepare_pair(ready,stop,work) && !stop && runs==2);
        assert(prepare_pair(ready,stop,work)==3 && runs==2);
    }
    {
        std::atomic<bool> ready{};
        std::atomic<unsigned> stop{};
        unsigned calls=0;
        auto sequential=[&](unsigned i){assert(i==calls++);ready=true;return true;};
        assert(!prepare_pair(ready,stop,sequential,NoThread{}) && calls==2);
    }
    for(int mode=0;mode<4;++mode) {
        std::atomic<bool> ready{};
        std::atomic<unsigned> stop{unsigned(mode==3)},runs{};
        auto early=[&](unsigned i) {
            ++runs;
            assert(!i);
            if(!mode) throw std::runtime_error("reject");
            if(mode==2) stop=1;
            return mode!=2;
        };
        assert(prepare_pair(ready,stop,early)==3 && stop);
        assert(runs==unsigned(mode!=3));
    }
    {
        std::atomic<bool> ready{};
        std::atomic<unsigned> stop{};
        auto gpu_fail=[&](unsigned i) {
            if(i) throw std::runtime_error("shaders");
            ready=true;
            wait_until(stop);
            return true;
        };
        assert(prepare_pair(ready,stop,gpu_fail)==2 && stop);
    }
    {
        std::atomic<bool> ready{},second{},joined{};
        std::atomic<unsigned> stop{};
        auto cpu_fail=[&](unsigned i) {
            if(!i) {
                ready=true;
                wait_until(second);
                return false;
            }
            second=true;
            wait_until(stop);
            joined=true;
            return false;
        };
        assert(prepare_pair(ready,stop,cpu_fail)==3 && stop && joined);
    }
}
