// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "pack.hpp"
#include "common/xxhash.h"
#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <mutex>
#include <new>
#include <sys/stat.h>
#include <unistd.h>

namespace xc::pack {
inline bool cache_write(int fd,uint64_t at,const void* bytes,size_t len) {
    auto p=static_cast<const uint8_t*>(bytes);
    while (len) {
        auto n=pwrite(fd,p,len,at);
        if (n<0 && errno==EINTR) continue;
        if (n<=0) return false;
        len-=n; p+=n; at+=n;
    }
    return true;
}

// 只记连续解码得到的输出边界和包内偏移。没有指针、字典或熵表。
class NupIndex {
    using U=uint64_t;
    struct Row {
        U start,source;
        uint32_t length,kind;
    };
    struct Header {
        U magic,tag,offset,size,stored,count,bytes,hash;
    };
    static_assert(sizeof(Row)==24 && sizeof(Header)==64);
    static constexpr U magic=0x315844494b4c4258ull, maxRows=400000;
    const U tag,offset,size,stored;
    std::string path;
    mutable std::mutex guard;
    std::vector<Row> rows;
    U covered=0,saved=0;
    // 仅构造时完整读回并通过校验的索引不可变。续建中的表即使写完也保持原锁语义。
    bool read_only=false;
    auto read_lock() const {
        std::unique_lock lock(guard,std::defer_lock);
        if (!read_only) lock.lock();
        return lock;
    }
    bool valid(const Row& r,U start) const {
        return r.start==start && r.length && r.length<=131072 && r.length<=size-start &&
               r.kind<=2 && r.source>=3 && r.source<stored &&
               (r.kind!=0 || r.length<=stored-r.source);
    }
    std::atomic<U> directCount{},directBytes{};
    bool restore(int fd) {
        Header h{};
        struct stat st{};
        if (fd<0 || fstat(fd,&st) || !S_ISREG(st.st_mode) || !fetch(fd,0,&h,sizeof h) ||
            h.magic!=magic || h.tag!=tag || h.offset!=offset || h.size!=size ||
            h.stored!=stored || !h.count || h.count>maxRows || h.bytes>size ||
            U(st.st_size)!=sizeof h+h.count*sizeof(Row)) return false;
        std::vector<Row> data(h.count);
        auto n=h.count*sizeof(Row);
        if (!fetch(fd,sizeof h,data.data(),n) || XXH64(data.data(),n,tag)!=h.hash) return false;
        U end=0,prev=0;
        for (auto& row:data) {
            if (!valid(row,end) || row.source<=prev) return false;
            end+=row.length;
            prev=row.source;
        }
        if (end!=h.bytes) return false;
        rows.swap(data); covered=saved=end;
        return true;
    }
public:
    NupIndex(const Entry& e,const std::string& base):
        tag(e.tag),offset(e.offset),size(e.size),stored(e.stored),
        path(base+".blocks-v1-"+std::to_string(offset)) {
        int fd=open(path.c_str(),O_RDONLY|O_NOFOLLOW|O_NONBLOCK);
        if (fd>=0) { read_only=restore(fd) && covered==size; close(fd); }
    }
    U bytes() const { auto lock=read_lock(); return covered; }
    U hits() const { return directCount.load(); }
    U copied() const { return directBytes.load(); }
    // 仅完全由原文或重复字节组成的定位窗口能够直接从原包还原。
    bool recoverable(U pos,U len) const {
        auto lock=read_lock();
        if (!len || pos>=covered || len>covered-pos) return false;
        auto it=std::upper_bound(rows.begin(),rows.end(),pos,
            [](U at,const Row& row){return at<row.start;});
        if (it==rows.begin()) return false;
        for (--it;it!=rows.end() && it->start<pos+len;++it)
            if (it->kind==2) return false;
        return true;
    }
    // 先核对完整逻辑区间，再释放索引锁做 I/O。混合压缩区间整体回退。
    bool direct(int fd,U pos,void* out,size_t len,bool foreground=true) {
        if (!len || !out || pos>size || len>size-pos) return false;
        Row local[16];
        std::vector<Row> extra;
        const Row* rowsUsed=local;
        size_t count=0;
        {
            auto lock=read_lock();
            if (pos+len>covered) return false;
            auto first=std::upper_bound(rows.begin(),rows.end(),pos,
                [](U at,const Row& row){return at<row.start;});
            if (first==rows.begin()) return false;
            --first;
            auto end=first;
            while (end!=rows.end() && end->start<pos+len) {
                if (end->kind==2) return false;
                ++end;
            }
            count=end-first;
            // 完整表由当前对象持有，不会扩容；部分表仍需在释放锁前复制记录。
            if (read_only) rowsUsed=&*first;
            else if (count<=16) std::copy(first,end,local);
            else { extra.assign(first,end); rowsUsed=extra.data(); }
        }
        auto dst=static_cast<uint8_t*>(out);
        // 进场的 512 KiB 请求常跨九个原文块。一次读取中间的三字节块头，
        // 再按已校验偏移复制。仅为连续原文块启用，限制临时区大小。
        std::unique_ptr<uint8_t[]> buffer;
        if (count>=2 && count<=16 && len<=512*1024) {
            bool adjacent=rowsUsed[0].kind==0;
            for (size_t j=1;adjacent && j<count;++j) {
                const auto& prev=rowsUsed[j-1];
                adjacent=rowsUsed[j].kind==0 && rowsUsed[j].source-prev.source==prev.length+3;
            }
            if (adjacent) {
                size_t span=len+3*(count-1);
                buffer.reset(new(std::nothrow) uint8_t[span]);
                U at=offset+rowsUsed[0].source+(pos-rowsUsed[0].start);
                if (buffer && !fetch(fd,at,buffer.get(),span)) return false;
            }
        }
        for (size_t i=0;i<count;++i) {
            const auto& row=rowsUsed[i];
            U a=std::max(pos,row.start),b=std::min(pos+len,row.start+row.length);
            if (buffer) {
                std::memcpy(dst+(a-pos),buffer.get()+(a-pos)+3*i,b-a);
            } else if (row.kind==0) {
                if (!fetch(fd,offset+row.source+(a-row.start),dst+(a-pos),b-a)) return false;
            } else {
                uint8_t value;
                if (!fetch(fd,offset+row.source,&value,1)) return false;
                std::memset(dst+(a-pos),value,b-a);
            }
        }
        if (foreground) {
            ++directCount;
            directBytes+=len;
        }
        return true;
    }
    void note(U pos,U source,unsigned len,unsigned kind) {
        if (read_only) return;
        std::lock_guard lock(guard);
        Row row{pos,source,len,kind};
        if (rows.size()>=maxRows || !valid(row,covered) ||
            (!rows.empty() && source<=rows.back().source)) return;
        rows.push_back(row); covered+=len;
    }
    // 在挂载后进度检查或后台扫描结束时发布。部分索引也只能覆盖已验证的前缀。
    bool publish() {
        if (read_only) return false;
        std::lock_guard lock(guard);
        if (!covered || saved==covered) return false;
        auto tmp=path+".partial";
        if (unlink(tmp.c_str()) && errno!=ENOENT) return false;
        int fd=open(tmp.c_str(),O_WRONLY|O_CREAT|O_EXCL,0600);
        if (fd<0) return false;
        auto n=rows.size()*sizeof(Row);
        Header h{magic,tag,offset,size,stored,rows.size(),covered,XXH64(rows.data(),n,tag)};
        bool ok=cache_write(fd,0,&h,sizeof h) && cache_write(fd,sizeof h,rows.data(),n);
        if (close(fd) || !ok || std::rename(tmp.c_str(),path.c_str())) return false;
        saved=covered;
        return true;
    }
};
}
