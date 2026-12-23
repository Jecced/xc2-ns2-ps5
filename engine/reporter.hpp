// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "metrics.hpp"
#include <condition_variable>
#include <mutex>
#include <thread>

namespace xc::ps5 {
inline std::atomic<bool> log_failed{};
// 日志落后时只保留最新一份等待写出的快照。磁盘操作始终在锁外进行。
class Reporter {
    std::mutex mu;
    std::condition_variable cv;
    Monitor next;
    int mode{};
    std::string file,cache,reason;
    uint64_t dims{};
    void (*flush_log)(){};
    bool pending{},stop{};
    std::thread worker;
    void run() {
        std::unique_lock lock(mu);
        for (;;) {
            cv.wait(lock,[&]{return stop || pending;});
            if (!pending) return;
            auto snap=next;
            auto path=file,tag=cache,why=reason;
            auto method=mode;
            auto resolution=dims;
            auto flush=flush_log;
            pending=false;
            lock.unlock();
            snap.reason=why.c_str();
            log_failed=!snap.report(path.c_str(),method,tag.c_str(),512*1024,resolution);
            if (flush) flush();
            lock.lock();
        }
    }
public:
    void push(const Monitor& snap,int method,const char* tag,const char* path="logs/xc2-performance.log",
              void (*flush)()=nullptr) {
        if (!snap.logging) return;
        std::lock_guard lock(mu);
        if (stop) return;
        if (!worker.joinable()) {
            try { worker=std::thread([this]{run();}); }
            catch (...) { log_failed=true; return; }
        }
        next=snap;
        mode=method;
        cache=tag;
        reason=snap.reason;
        file=path;
        dims=render_extent.load();
        flush_log=flush;
        pending=true;
        cv.notify_one();
    }
    void close() {
        {
            std::lock_guard lock(mu);
            stop=true;
            cv.notify_one();
        }
        if (worker.joinable()) worker.join();
    }
    ~Reporter() { close(); }
};
inline Reporter reporter;
}
