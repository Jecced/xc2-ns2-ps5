// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "block_crc.hpp"
#include "pack.hpp"
#include "zstd.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <list>
#include <mutex>
#include <thread>

namespace xc::pack {
class ChunkReader {
    using U=uint64_t;
    using Buffer=std::vector<uint8_t>;
    static bool decode(int fd,const Entry& e,U i,Buffer& out) {
        if (!e.chunks || i>=e.chunks->size() || i*chunk_size>=e.size) return false;
        const auto& c=(*e.chunks)[i];
        const auto size=std::min(chunk_size,e.size-i*chunk_size);
        if (!c.stored || c.stored>size || c.offset>e.stored || c.stored>e.stored-c.offset)
            return false;
        out.resize(size);
        if (c.stored==size) {
            if (!fetch(fd,e.offset+c.offset,out.data(),size)) return false;
        } else {
            Buffer in(c.stored);
            if (!fetch(fd,e.offset+c.offset,in.data(),in.size()) ||
                ZSTD_getFrameContentSize(in.data(),in.size())!=size ||
                ZSTD_findFrameCompressedSize(in.data(),in.size())!=in.size() ||
                ZSTD_decompress(out.data(),size,in.data(),in.size())!=size) return false;
        }
        return block_crc(out.data(),out.size())==c.crc;
    }
    // 前台线程立即解当前块，后台线程只处理跨块请求和已连续读取的后续块。
    // 每个读取器独享输入描述符的使用期，任务不保留来宾缓冲区指针。
    struct Page {
        Entry entry;
        U number;
        bool done=false,ok=false;
        Buffer data;
        Page(const Entry& e,U i):entry(e),number(i) {}
    };
    using Ptr=std::shared_ptr<Page>;
    using List=std::list<Ptr>;
    std::mutex guard;
    std::condition_variable ready,work;
    List cache;
    std::map<U,List::iterator> lookup;
    std::deque<Ptr> queue;
    std::thread worker;
    bool stop=false,disabled=false;
    static constexpr size_t capacity=256,depth=4;
    std::atomic<U> hits{},loads{},prefetched{},failed{},requests{},micros{},worst{};
    Ptr find(const Entry& e,U i) {
        auto it=lookup.find(i);
        if (it==lookup.end()) return {};
        auto item=*it->second;
        if (item->entry.chunks!=e.chunks || item->entry.offset!=e.offset ||
            item->entry.size!=e.size || item->entry.stored!=e.stored) return {};
        cache.splice(cache.begin(),cache,it->second);
        return item;
    }
    // 锁内只操作队列与索引。外部调用持有共享引用，淘汰时不影响正在复制的数据。
    Ptr add(const Entry& e,U i) {
        auto node=std::make_shared<Page>(e,i);
        auto old=lookup.find(i);
        if (old!=lookup.end()) {
            cache.erase(old->second);
            lookup.erase(old);
        }
        if (cache.size()==capacity) {
            lookup.erase(cache.back()->number);
            cache.pop_back();
        }
        cache.push_front(node);
        lookup[i]=cache.begin();
        return node;
    }
    void load(int fd,const Ptr& item) {
        bool ok=false;
        try { ok=decode(fd,item->entry,item->number,item->data); }
        catch (...) { ok=false; }
        ++loads;
        std::lock_guard lock(guard);
        item->ok=ok;
        item->done=true;
        if (!ok) {
            ++failed;
            auto it=lookup.find(item->number);
            if (it!=lookup.end() && *it->second==item) {
                cache.erase(it->second);
                lookup.erase(it);
            }
        }
        ready.notify_all();
    }
    void run(int fd) {
        for (;;) {
            std::unique_lock lock(guard);
            work.wait(lock,[&]{return stop || !queue.empty();});
            if (stop) return;
            auto item=queue.front();
            queue.pop_front();
            lock.unlock();
            load(fd,item);
        }
    }
    void ahead(int fd,const Entry& e,U first,U end) {
        if (disabled || first>=end || queue.size()>=depth) return;
        if (!worker.joinable()) {
            try { worker=std::thread([this,fd]{run(fd);}); }
            catch (...) { disabled=true; return; }
        }
        for (auto i=first;i<end && queue.size()<depth;++i) {
            if (find(e,i)) continue;
            // 队列分配失败时不能让未调度的块留在索引中，使前台永久等待。
            queue.emplace_back();
            try { queue.back()=add(e,i); }
            catch (...) { queue.pop_back(); work.notify_one(); throw; }
            ++prefetched;
        }
        work.notify_one();
    }
public:
    ~ChunkReader() {
        if (!worker.joinable()) return;
        {
            std::lock_guard lock(guard);
            stop=true;
        }
        work.notify_one();
        worker.join();
    }
    std::string stats() const {
        const auto count=requests.load();
        return "chunk_loads="+std::to_string(loads.load())+" chunk_hits="+std::to_string(hits.load())+
               " chunk_requests="+std::to_string(count)+" chunk_avg_us="+std::to_string(count?micros.load()/count:0)+
               " chunk_max_us="+std::to_string(worst.load())+
               " chunk_prefetch="+std::to_string(prefetched.load())+" chunk_failed="+std::to_string(failed.load());
    }
    bool read(int fd,const Entry& e,U pos,void* out,size_t len) {
        if (pos>e.size || len>e.size-pos || (!out && len)) return false;
        auto* dst=static_cast<uint8_t*>(out);
        if (!e.chunks) return false;
        const auto begin=std::chrono::steady_clock::now();
        const auto end=pos+len;
        while (len) {
            const auto i=pos/chunk_size;
            std::unique_lock lock(guard);
            auto item=find(e,i);
            const bool owner=!item;
            if (owner) item=add(e,i);
            else ++hits;
            // 只为跨块读取或正好读到块尾的流式请求预读，随机小读不扩大范围。
            const auto until=std::min<U>({i+1+depth,end/chunk_size+1,e.chunks->size()});
            try { ahead(fd,e,i+1,until); }
            catch (...) { disabled=true; work.notify_one(); }
            if (owner) {
                lock.unlock();
                load(fd,item);
            } else {
                ready.wait(lock,[&]{return item->done;});
                lock.unlock();
            }
            if (!item->ok) return false;
            auto& data=item->data;
            const auto start=pos%chunk_size;
            size_t n=std::min(len,data.size()-start);
            std::memcpy(dst,data.data()+start,n);
            dst+=n; pos+=n; len-=n;
        }
        U dt=std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now()-begin).count();
        micros.fetch_add(dt,std::memory_order_relaxed);
        ++requests;
        U best=worst.load();
        while (dt>best && !worst.compare_exchange_weak(best,dt)) {}
        return true;
    }
};
}
