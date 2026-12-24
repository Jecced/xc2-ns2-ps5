// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "nup_index.hpp"
#include <list>
#include <tuple>

namespace xc::pack {
// 只缓存实际请求触及的压缩页。固定槽位避免长时间游玩时文件持续增长。
// 每个槽先写数据，再写含来源、位置和内容校验的记录。中断只损失未提交的页。
class NupPages {
    using U=uint64_t;
    static constexpr U page=65536, magic=0x315347504e4358ull;
    struct Row {
        U offset,tag,stored,pos,len,hash;
        auto key() const { return std::tuple(offset,tag,stored,pos); }
        U digest(const void* data) const {
            return XXH64(data,len,XXH64(this,offsetof(Row,hash),magic));
        }
    };
    static_assert(sizeof(Row)==48);
    using Key=std::tuple<U,U,U,U>;
    using Slots=std::list<size_t>;
    int fd=-1;
    U dataAt=0;
    std::mutex guard;
    std::vector<Row> rows;
    Slots order;
    std::map<Key,Slots::iterator> active;
    std::atomic<U> hits{},writes{},evictions{},bad{},failed{};
    bool reused=false;
    // 早期测试版从末槽向前写，文件长度会直接达到上限。仅迁移这种布局，
    // 逐页验证，完整写到同目录新文件后原子替换。正常升序布局不复制。
    void compact(const std::string& path,U length) {
        if (length!=dataAt+rows.size()*page || rows.front().tag || !rows.back().tag) return;
        size_t first=0;
        while (first<rows.size() && !rows[first].tag) ++first;
        if (first<rows.size()/2) return;
        auto tmp=path+".compact";
        int next=open(tmp.c_str(),O_RDWR|O_CREAT|O_EXCL,0600);
        if (next<0) return;
        std::vector<uint8_t> buf(page);
        bool ok=true;
        for (size_t i=first;i<rows.size() && ok;++i) {
            const Row& r=rows[i];
            ok=r.tag && r.len && r.len<=page && !(r.pos%page) &&
               fetch(fd,dataAt+i*page,buf.data(),r.len) && r.digest(buf.data())==r.hash &&
               cache_write(next,dataAt+(i-first)*page,buf.data(),r.len);
        }
        if (ok && cache_write(next,0,rows.data()+first,(rows.size()-first)*sizeof(Row)) &&
            !std::rename(tmp.c_str(),path.c_str())) {
            close(fd); fd=next;
            std::rotate(rows.begin(),rows.begin()+first,rows.end());
        } else { close(next); unlink(tmp.c_str()); }
    }
    bool get(const Row& want,void* data) {
        Row row{};
        size_t slot=0;
        {
            std::lock_guard lock(guard);
            auto it=active.find(want.key());
            if (it==active.end()) return false;
            order.splice(order.end(),order,it->second);
            slot=*it->second;
            row=rows[slot];
        }
        // 并发替换时仍按捕获的旧记录验内容，失败回原包，绝不使用新槽的字节。
        if (row.len==want.len && fetch(fd,dataAt+slot*page,data,row.len) && row.digest(data)==row.hash) {
            ++hits;
            return true;
        }
        ++bad;
        std::lock_guard lock(guard);
        auto it=active.find(want.key());
        if (it!=active.end() && *it->second==slot && rows[slot].hash==row.hash) {
            order.splice(order.begin(),order,it->second);
            active.erase(it);
            rows[slot]={};
        }
        return false;
    }
    void put(Row r,const void* data) {
        r.hash=r.digest(data);
        std::lock_guard lock(guard);
        if (active.count(r.key()) || failed.load()>=3) return;
        auto slot=order.front();
        auto& old=rows[slot];
        if (old.tag) { active.erase(old.key()); ++evictions; }
        old={};
        if (!cache_write(fd,dataAt+slot*page,data,r.len) ||
            !cache_write(fd,slot*sizeof(Row),&r,sizeof r)) { ++failed; return; }
        active.emplace(r.key(),order.begin());
        old=r;
        order.splice(order.end(),order,order.begin());
        ++writes;
    }
public:
    explicit NupPages(const std::string& path,size_t slots=8192) {
        if (!slots || slots>8192) return;
        fd=open(path.c_str(),O_RDWR|O_CREAT|O_NOFOLLOW|O_NONBLOCK,0600);
        if (fd<0) return;
        struct stat st{};
        dataAt=slots*sizeof(Row);
        if (fstat(fd,&st) || !S_ISREG(st.st_mode) || U(st.st_size)>dataAt+slots*page) {
            close(fd); fd=-1; return;
        }
        rows.resize(slots);
        if (U(st.st_size)>=dataAt && !fetch(fd,0,rows.data(),dataAt)) {
            close(fd); fd=-1; return;
        }
        compact(path,st.st_size);
        Slots free;
        for (size_t i=0;i<slots;++i) {
            auto& row=rows[i];
            if (!row.tag || !row.len || row.len>page || row.pos%page ||
                dataAt+i*page+row.len>U(st.st_size) || active.count(row.key())) {
                row={}; free.push_back(i);
            } else active.emplace(row.key(),order.insert(order.end(),i));
        }
        order.splice(order.begin(),free);
        reused=!active.empty();
    }
    bool ready() const { return reused; }
    ~NupPages() { if (fd>=0) close(fd); }
    std::string stats() const {
        return " hot_hits="+std::to_string(hits.load())+" hot_writes="+std::to_string(writes.load())+
               " evicted="+std::to_string(evictions.load())+" hot_bad="+std::to_string(bad.load())+
               " hot_errors="+std::to_string(failed.load());
    }
    template<class Read>
    bool serve(const Entry& e,U pos,void* out,size_t len,Read read) {
        if (!out || !len || pos>e.size || len>e.size-pos) return false;
        if (fd<0 || !e.tag || !e.blocks) return read(pos,out,len);
        auto dst=static_cast<uint8_t*>(out);
        std::vector<uint8_t> scratch;
        while (len) {
            U start=pos-pos%page,skip=pos-start;
            size_t bytes=std::min<U>(page,e.size-start);
            size_t n=std::min<size_t>(len,bytes-skip);
            if (bytes!=n && scratch.empty()) scratch.resize(page);
            auto buf=bytes==n?dst:scratch.data();
            Row r{e.offset,e.tag,e.stored,start,bytes,0};
            if (!get(r,buf)) {
                if (!read(start,buf,bytes)) return false;
                put(r,buf);
            }
            if (bytes!=n) std::memcpy(dst,buf+skip,n);
            pos+=n; dst+=n; len-=n;
        }
        return true;
    }
};
}
