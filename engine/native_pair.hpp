// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <atomic>
#include <chrono>
#include <thread>
#include <utility>

namespace xc::boot {
struct StartWorker {
    template<class Task> std::thread operator()(Task job) const {return std::thread(std::move(job));}
};

// 只在第一次启动准备调用。两项任务各有自己的进度计数和产物，后续阶段必须等两者退出。
// 返回值低两位分别表示程序和着色器未就绪。创建线程失败时仍在当前线程顺序完成。
template<class Run,class Start=StartWorker>
unsigned prepare_pair(std::atomic<bool>& ready,std::atomic<unsigned>& stop,Run run,Start start={}) {
    if(stop || ready) return 3;
    auto attempt=[&](unsigned i) noexcept {
        if(!stop) try {return run(i);} catch(...) {}
        return false;
    };
    bool graphics=false;
    auto shaders=[&] {
        // 仅短暂等待读取七模块，不和 CPU 争用原包读取器。取消时不等待主线程回调。
        while(!ready && !stop) std::this_thread::sleep_for(std::chrono::milliseconds(4));
        if(ready && !stop) {
            graphics=attempt(1);
            if(!graphics) stop=1;
        }
    };
    std::thread worker;
    try {worker=start(shaders);} catch(...) {}
    bool program=attempt(0) && ready;
    if(!program) stop=1;
    if(worker.joinable()) worker.join();
    else if(program && !stop) shaders();
    return (program?0u:1u)|(graphics?0u:2u);
}
}
