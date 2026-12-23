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
        if (fd>=0) { restore(fd); close(fd); }
    }
    U bytes() const { std::lock_guard lock(guard); return covered; }
    U hits() const { return directCount.load(); }
    U copied() const { return directBytes.load(); }
    // 先核对完整逻辑区间，再释放索引锁做 I/O。混合压缩区间整体回退。
    bool direct(int fd,U pos,void* out,size_t len,bool foreground=true) {
        if (!len || !out || pos>size || len>size-pos) return false;
        Row local[8];
        std::vector<Row> extra;
        const Row* rowsUsed=local;
        size_t count=0;
        {
            std::lock_guard lock(guard);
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
            if (count<=8) std::copy(first,end,local);
            else { extra.assign(first,end); rowsUsed=extra.data(); }
        }
        auto dst=static_cast<uint8_t*>(out);
        for (size_t i=0;i<count;++i) {
            const auto& row=rowsUsed[i];
            U a=std::max(pos,row.start),b=std::min(pos+len,row.start+row.length);
            if (row.kind==0) {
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
        std::lock_guard lock(guard);
        Row row{pos,source,len,kind};
        if (rows.size()>=maxRows || !valid(row,covered) ||
            (!rows.empty() && source<=rows.back().source)) return;
        rows.push_back(row); covered+=len;
    }
    // 在挂载后进度检查或后台扫描结束时发布。部分索引也只能覆盖已验证的前缀。
    bool publish() {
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
