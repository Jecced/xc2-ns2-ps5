// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "memory_relief.hpp"
#include <cstdlib>
#include <cstring>
#include <mutex>

namespace xc::ps5 {
// 命令正在录制或被 GPU 后端引用时不在本表中。固定数组使归还和紧急回收均不必分配。
struct CommandCache {
    struct Block { uint8_t* ptr{}; size_t cap{}; };
    static constexpr size_t limit=16u<<20, maxBlock=4u<<20, slots=64;
    Block idle[slots]{};
    size_t count{},bytes{};
    std::mutex lock;
    std::atomic<uint8_t*> rescue{};

    void prepare() {
        if(!rescue.load()) rescue.store(static_cast<uint8_t*>(std::malloc(maxBlock)));
    }
    bool keep(Block b) {
        if(!b.ptr || b.cap<16384 || b.cap>maxBlock || relief.conserve()) return false;
        std::lock_guard guard(lock);
        if(count==slots || bytes>limit-b.cap || relief.conserve()) return false;
        idle[count++]=b;
        bytes+=b.cap;
        return true;
    }
    Block take(size_t minimum) {
        std::lock_guard guard(lock);
        size_t best=count;
        for(size_t i=0;i<count;++i)
            if(idle[i].cap>=minimum && (best==count || idle[i].cap<idle[best].cap)) best=i;
        if(best==count) return {};
        auto b=idle[best];
        idle[best]=idle[--count];
        bytes-=b.cap;
        return b;
    }
    size_t drain() {
        Block retired[slots];
        size_t n,freed;
        {
            std::lock_guard guard(lock);
            n=count; freed=bytes;
            for(size_t i=0;i<n;++i) retired[i]=idle[i];
            count=bytes=0;
        }
        for(size_t i=0;i<n;++i) std::free(retired[i].ptr);
        return freed;
    }
    void shutdown() {
        drain();
        std::free(rescue.exchange(nullptr));
    }
    ~CommandCache() { shutdown(); }

    template<class Realloc>
    bool grow(uint8_t*& ptr,size_t& cap,size_t len,size_t need,Realloc resize) {
        if(len>cap || need>SIZE_MAX-4095) return false;
        if(need<=cap) return true;
        const size_t exact=(need+4095)&~size_t(4095);
        const size_t target=cap && cap<=(SIZE_MAX/2) && cap*2>exact ? cap*2 : exact;
        auto adopt=[&](Block b) {
            if(len) std::memcpy(b.ptr,ptr,len);
            std::free(ptr);
            ptr=b.ptr; cap=b.cap;
        };
        if(!ptr) {
            if(auto b=take(need);b.ptr) {adopt(b);return true;}
        }
        if(auto* p=resize(ptr,target)) {ptr=p;cap=target;return true;}
        relief.signal();
        auto b=take(need);
        drain();
        relief.trimCpu();
        if(b.ptr) adopt(b);
        else if(auto* p=resize(ptr,exact)) {ptr=p;cap=exact;}
        else {
            if(need>maxBlock) return false;
            auto* p2=rescue.exchange(nullptr);
            if(!p2) return false;
            adopt({p2,maxBlock});
            ++relief.rescued;
        }
        ++relief.cmdHits;
        return true;
    }
};
inline CommandCache& commands() {
    static CommandCache pool;
    return pool;
}
}
