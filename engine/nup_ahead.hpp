// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "nup_index.hpp"
#include <condition_variable>
#include <thread>

namespace xc::pack {
// 同一读取器只有一个待取区间。只取索引可直接还原的块，不触碰来宾缓冲区或解码锁。
class NupAhead {
    using U=uint64_t;
    static constexpr size_t window=256*1024;
    struct Range {
        std::shared_ptr<NupIndex> map;
        U start=0;
        size_t len=0;
    };
    int fd;
    std::mutex guard;
    std::condition_variable cv;
    std::thread worker;
    Range ready,pending;
    std::vector<uint8_t> bytes;
    const NupIndex* previous=nullptr;
    U next=0;
    bool stop=false,busy=false;
    std::atomic<U> hits{},issued{};
    void run() {
        std::unique_lock lock(guard);
        std::vector<uint8_t> buf;
        for (;;) {
            cv.wait(lock,[&]{return stop || pending.map;});
            if (stop) return;
            auto task=std::move(pending);
            busy=true;
            lock.unlock();
            bool ok=false;
            try {
                buf.resize(task.len);
                ok=task.map->direct(fd,task.start,buf.data(),task.len,false);
            } catch (...) { ok=false; }
            lock.lock();
            busy=false;
            if (ok) { ready=std::move(task); bytes.swap(buf); }
        }
    }
public:
    explicit NupAhead(int file):fd(file) {}
    ~NupAhead() {
        if (worker.joinable()) {
            { std::lock_guard lock(guard); stop=true; }
            cv.notify_one();
            worker.join();
        }
    }
    bool copy(const Entry& e,U pos,void* out,size_t len) {
        if (!e.blocks || len<4096 || len>window) return false;
        std::lock_guard lock(guard);
        bool match=ready.map==e.blocks && pos>=ready.start && pos-ready.start<=ready.len &&
                   len<=ready.len-(pos-ready.start);
        if (match) {
            std::memcpy(out,bytes.data()+(pos-ready.start),len);
            ++hits;
        }
        bool seq=previous==e.blocks.get() && next==pos;
        previous=e.blocks.get(); next=pos+len;
        U start=match?ready.start+ready.len:next;
        if (!seq || busy || pending.map || stop || start>=e.size ||
            (match && start-next>window/4) || e.blocks->bytes()<=start) return match;
        if (!worker.joinable()) {
            try { worker=std::thread([this]{run();}); }
            catch (...) { stop=true; return match; }
        }
        pending={e.blocks,start,static_cast<size_t>(std::min<U>(window,e.size-start))};
        ++issued;
        cv.notify_one();
        return match;
    }
    U count() const { return hits.load(); }
    U attempts() const { return issued.load(); }
};
}
