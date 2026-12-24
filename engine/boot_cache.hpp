// SPDX-License-Identifier: GPL-3.0-or-later
// 只记录启动期的实际读取区间。不保存路径、解码器状态、程序模块或存档。
#pragma once
#include "pack.hpp"
#include "common/xxhash.h"
#include <atomic>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <mutex>
#include <sys/stat.h>
#include <tuple>
#include <utility>
#include <unistd.h>

namespace xc::pack {
class BootCache {
    using U=uint64_t;
    using Id=std::array<uint8_t,64>;
    using Key=std::tuple<U,U,U,U>;
    // 第三版按实际填充的页记录小请求，旧版的零散片段不可视为完整页面。
    static constexpr U magic=0x33434f4f42324358ull;
    // 首轮只含启动慢读。单独标记，提前退出后仍能复用并继续采集完整启动轨迹。
    static constexpr U initialMagic=0x31494e4942324358ull;
    std::unique_ptr<BootCache> initial;
    static constexpr U limit=192ull<<20, maxRows=32768;
    struct Header { U format,bytes,count,checksum; Id id; };
    struct Row {
        U source,tag,pos,len,slot,hash;
        Key key() const { return {source,tag,pos,len}; }
    };
    std::string file,tmp;
    Id id{};
    std::map<Key,Row> index;
    std::mutex guard;
    int fd=-1;
    U used=0;
    // 小记录合并写入，避免冷启动时每个几十字节的请求都触发一次磁盘写。
    std::vector<uint8_t> batch;
    bool flush() {
        if (batch.empty()) return true;
        if (!put(sizeof(Header)+used-batch.size(),batch.data(),batch.size())) return false;
        batch.clear();
        return true;
    }
    bool recording=false;
    bool readonly=false;
    std::atomic<bool> accepting{};
    std::atomic<U> hits{},misses{},bad{};
    bool put(U at,const void* ptr,size_t n) {
        auto b=static_cast<const uint8_t*>(ptr);
        while (n) {
            ssize_t r=pwrite(fd,b,n,at);
            if (r<0 && errno==EINTR) continue;
            if (r<=0) return false;
            at+=r; b+=r; n-=r;
        }
        return true;
    }
    bool restore(U format=magic) {
        Header h{};
        struct stat st{};
        if (fd<0 || fstat(fd,&st) || !S_ISREG(st.st_mode) || !fetch(fd,0,&h,sizeof h) ||
            h.format!=format || h.id!=id || !h.count || h.count>maxRows || h.bytes>limit ||
            U(st.st_size)!=sizeof h+h.bytes+h.count*sizeof(Row)) return false;
        std::vector<Row> rows(h.count);
        const auto n=rows.size()*sizeof(Row);
        if (!fetch(fd,sizeof h+h.bytes,rows.data(),n) ||
            XXH64(rows.data(),n,format)!=h.checksum) return false;
        for (auto& r:rows) {
            if (!r.len || r.slot>h.bytes || r.len>h.bytes-r.slot ||
                !index.emplace(r.key(),r).second) return false;
        }
        used=h.bytes;
        return true;
    }
public:
    struct Stats { U records,bytes,hits,misses,bad; bool saved; };
    ~BootCache() { if (fd>=0) close(fd); }
    // 只读校验与生成分开，读取失败时不删除已有文件。
    bool open_readonly(const std::string& path,const Id& identity) {
        if (fd>=0) return false;
        readonly=true; id=identity;
        fd=open(path.c_str(),O_RDONLY|O_NOFOLLOW|O_NONBLOCK);
        accepting=restore();
        return accepting;
    }
    // 挂载时调用一次。只在临时文件完整写入后才替换旧缓存。
    const char* start(const std::string& path,const Id& identity,bool resume=false) {
        file=path; id=identity;
        fd=open(file.c_str(),O_RDONLY|O_NOFOLLOW|O_NONBLOCK);
        if (restore()) { accepting=true; return "ready"; }
        if (resume && fd>=0) {
            auto prior=std::make_unique<BootCache>();
            prior->id=id;
            prior->fd=fd;
            fd=-1;
            if (prior->restore(initialMagic)) {
                prior->accepting=true;
                prior->readonly=true;
                initial=std::move(prior);
            }
        }
        if (fd>=0) { close(fd); fd=-1; }
        index.clear();
        tmp=file+".partial";
        // 若上次异常退出，只移除本缓存的临时目录项，不跟随链接。
        if (unlink(tmp.c_str()) && errno!=ENOENT) { fd=-1; return "disabled"; }
        fd=open(tmp.c_str(),O_RDWR|O_CREAT|O_EXCL,0600);
        if (fd<0) return "disabled";
        batch.reserve(1u<<20);
        recording=true;
        accepting=true;
        return initial ? "extending" : "recording";
    }
    bool needs_initial() const { return recording && accepting && !initial; }
    bool checkpoint() {
        if (!needs_initial() || index.empty() || !finish(true).saved) return false;
        close(fd);
        fd=-1;
        recording=false;
        index.clear();
        used=0;
        const auto mode=start(file,id,true);
        return initial && std::strcmp(mode,"extending")==0;
    }
    bool ready() const { return accepting && !recording; }
    bool get(const Entry& e,U pos,void* out,size_t len) {
        if (initial && initial->get(e,pos,out,len)) {
            // 只有实际命中的条目才会进入最终缓存，避免预取占用完整采集的预算。
            remember(e,pos,out,len);
            ++hits;
            return true;
        }
        if (!ready() || !e.tag || !len || !out || pos>e.size || len>e.size-pos) return false;
        // 已发布的索引不可变，允许多线程同时读。
        const auto& rows=std::as_const(index);
        auto it=rows.find({e.offset,e.tag,pos,len});
        if (it==rows.end()) { ++misses; return false; }
        auto& r=it->second;
        if (!fetch(fd,sizeof(Header)+r.slot,out,len) || XXH64(out,len,e.tag^pos)!=r.hash) {
            ++bad;
            if (accepting.exchange(false) && !readonly) unlink(file.c_str());
            return false;
        }
        ++hits;
        return true;
    }
    void remember(const Entry& e,U pos,const void* data,size_t n) {
        if (!recording || !accepting || !e.tag || !n || !data || pos>e.size || n>e.size-pos) return;
        std::lock_guard lock(guard);
        if (!accepting || index.size()>=maxRows || n>limit-used) return;
        Row r{e.offset,e.tag,pos,n,used,0};
        if (index.count(r.key())) return;
        r.hash=XXH64(data,n,e.tag^pos);
        if (batch.size()+n>(1u<<20) && !flush()) { accepting=false; return; }
        if (n>=(1u<<20)) {
            if (!put(sizeof(Header)+used,data,n)) { accepting=false; return; }
        } else {
            auto b=static_cast<const uint8_t*>(data);
            batch.insert(batch.end(),b,b+n);
        }
        index.emplace(r.key(),r);
        used+=n;
    }
    Stats finish(bool first=false) {
        std::lock_guard lock(guard);
        bool saved=false;
        if (recording && accepting.exchange(false) && !index.empty() && flush()) {
            std::vector<Row> rows;
            rows.reserve(index.size());
            for (auto& pair:index) rows.push_back(pair.second);
            const auto n=rows.size()*sizeof(Row);
            const U format=first?initialMagic:magic;
            Header h{format,used,rows.size(),XXH64(rows.data(),n,format),id};
            saved=put(sizeof h+used,rows.data(),n) && put(0,&h,sizeof h) &&
                  !std::rename(tmp.c_str(),file.c_str());
        }
        return {index.size(),used,hits.load(),misses.load(),bad.load(),saved};
    }
};
}
