// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <array>
#include <condition_variable>
#include <mutex>
#include <thread>

namespace xc::ps5::full {
// 首编的整个生命周期只创建一次工作线程。提交线程也参与处理，创建失败时仍能独立完成。
// 每轮完成前后台线程都已停止访问任务，下一轮不会继续引用旧布局和着色器。
class Workers {
    std::mutex mutex;
    std::condition_variable start,idle;
    std::array<std::thread,3> threads;
    unsigned count=0,pending=0,epoch=0,active=0;
    bool stop=false;
    void* task=nullptr;
    void (*invoke)(void*) noexcept=nullptr;
    void loop(unsigned slot) {
        std::unique_lock lock(mutex);
        unsigned seen=0;
        for(;;) {
            start.wait(lock,[&]{return stop || seen!=epoch;});
            if(stop) break;
            seen=epoch;
            if(slot>=active) continue;
            auto fn=invoke;
            auto* data=task;
            lock.unlock();
            fn(data);
            lock.lock();
            if(!--pending) idle.notify_one();
        }
    }
public:
    explicit Workers(unsigned limit=3) {
        while(count<std::min<unsigned>(limit,threads.size())) {
            try { threads[count]=std::thread([this,slot=count]{loop(slot);}); }
            catch(...) { break; }
            ++count;
        }
    }
    template<class Run>
    void run(Run& fn,unsigned parallelism=4) {
        static_assert(noexcept(fn()));
        {
            std::lock_guard lock(mutex);
            task=&fn;
            invoke=[](void* data) noexcept { (*static_cast<Run*>(data))(); };
            // 固定选前几个线程，避免大任务轮流在全部线程堆里留下峰值。
            active=std::min(count,std::max(parallelism,1u)-1);
            pending=active;
            ++epoch;
        }
        start.notify_all();
        fn();
        std::unique_lock lock(mutex);
        idle.wait(lock,[&]{return pending==0;});
        task=nullptr;
        invoke=nullptr;
    }
    unsigned size() const { return count+1; }
    ~Workers() {
        {
            std::lock_guard lock(mutex);
            stop=true;
        }
        start.notify_all();
        for(auto& thread:threads) if(thread.joinable()) thread.join();
    }
};
}
