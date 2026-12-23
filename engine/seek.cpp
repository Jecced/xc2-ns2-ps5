// SPDX-License-Identifier: GPL-3.0-or-later
// 固定版 Zstd 的单帧随机读取。检查点只在当前进程有效，绝不反序列化外部解码器状态。
#include "seek.hpp"
#include <algorithm>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <list>
#include <mutex>
#include <unistd.h>
#define ZSTD_STATIC_LINKING_ONLY
#include "zstd.h"
#include "decompress/zstd_decompress_internal.h"

namespace xc::pack {
namespace {
using U=uint64_t;
using Bytes=std::vector<uint8_t>;
constexpr size_t MiB=1<<20, span=16*MiB, block=128*1024;
constexpr U capacity=4ull<<30;

// 仅在内存保留熵表和重复距离。无外部字典时，表指针只可能指向当前上下文或库的静态表。
struct Tables {
    ZSTD_entropyDTables_t data;
    const ZSTD_seqSymbol *ll,*ml,*of;
    unsigned lit,fse;
    void save(const ZSTD_DCtx& d) {
        data=d.entropy;
        lit=d.litEntropy; fse=d.fseEntropy;
        ll=d.LLTptr==d.entropy.LLTable ? nullptr : d.LLTptr;
        ml=d.MLTptr==d.entropy.MLTable ? nullptr : d.MLTptr;
        of=d.OFTptr==d.entropy.OFTable ? nullptr : d.OFTptr;
    }
    void apply(ZSTD_DCtx& d) const {
        d.entropy=data;
        d.litEntropy=lit; d.fseEntropy=fse;
        if (ll) d.LLTptr=ll;
        if (ml) d.MLTptr=ml;
        if (of) d.OFTptr=of;
    }
};
struct Point {
    U input,output,slot;
    Tables tables;
};
struct Journal {
    std::string name;
    int fd=-1;
    U end=0;
    unsigned checkpoints=0;
    std::map<U,std::map<U,Point>> by_file;
    ~Journal() { if (fd>=0) close(fd); }
    bool append(const uint8_t* src,size_t len) {
        if (len>capacity-end || name.empty()) return false;
        if (fd<0) {
            fd=open(name.c_str(),O_RDWR|O_CREAT|O_EXCL,0600);
            if (fd<0) return false;
            if (unlink(name.c_str())) { close(fd); fd=-1; return false; }
        }
        size_t done=0;
        while (done<len) {
            auto n=pwrite(fd,src+done,len-done,end+done);
            if (n<0 && errno==EINTR) continue;
            if (n<=0) return false;
            done+=n;
        }
        end+=len;
        return true;
    }
};
struct Stream {
    int fd;
    Entry file;
    Journal& journal;
    ZSTD_DCtx* ctx=ZSTD_createDCtx();
    ZSTD_frameHeader header{};
    Bytes input,output;
    U buffered=0,available=0,cursor=0,first=0,last=0;
    bool ended=false;
    Tables temp;
    Stream(int f,const Entry& e,Journal& j):fd(f),file(e),journal(j),input(std::min<U>(MiB,e.stored)) {}
    ~Stream() { ZSTD_freeDCtx(ctx); }
    const uint8_t* peek(size_t n) {
        if (cursor>file.stored || n>file.stored-cursor || n>input.size()) return nullptr;
        if (cursor<buffered || cursor+n>buffered+available) {
            buffered=cursor;
            available=std::min<U>(file.stored-cursor,input.size());
            if (!fetch(fd,file.offset+cursor,input.data(),available)) { available=0; return nullptr; }
        }
        return input.data()+(cursor-buffered);
    }
    bool init() {
        auto n=std::min<U>(file.stored,ZSTD_FRAMEHEADERSIZE_MAX);
        auto h=peek(n);
        if (!ctx || !h || ZSTD_getFrameHeader(&header,h,n)!=0 ||
            header.frameType!=ZSTD_frame || header.dictID || header.windowSize>8*MiB ||
            (header.frameContentSize!=ZSTD_CONTENTSIZE_UNKNOWN && header.frameContentSize!=file.size)) return false;
        output.resize(std::min<U>(file.size,header.windowSize+4*MiB)+block);
        return reset(nullptr);
    }
    bool resume(size_t history,const Tables* state) {
        if (ZSTD_isError(ZSTD_decompressBegin(ctx))) return false;
        if (state) state->apply(*ctx);
        return !history || !ZSTD_isError(ZSTD_insertBlock(ctx,output.data(),history));
    }
    bool reset(const Point* p) {
        ended=false;
        if (!p) {
            first=last=0;
            cursor=header.headerSize;
            return resume(0,nullptr);
        }
        cursor=p->input; last=p->output; first=last-header.windowSize;
        return fetch(journal.fd,p->slot,output.data(),header.windowSize) && resume(header.windowSize,&p->tables);
    }
    bool step() {
        if (ended) return false;
        auto h=peek(3);
        if (!h) return false;
        unsigned v=h[0]|(h[1]<<8)|(h[2]<<16);
        cursor+=3;
        size_t kind=(v>>1)&3, n=v>>3, payload=kind==1 ? 1 : n;
        if (kind==3 || n>header.blockSizeMax) return false;
        auto src=peek(payload);
        if (!src) return false;
        cursor+=payload;
        if (last-first+block>output.size()) {
            size_t keep=header.windowSize;
            temp.save(*ctx);
            std::memmove(output.data(),output.data()+(last-first-keep),keep);
            first=last-keep;
            if (!resume(keep,&temp)) return false;
        }
        auto dst=output.data()+(last-first);
        if (kind==2) {
            n=ZSTD_decompressBlock(ctx,dst,block,src,payload);
            if (ZSTD_isError(n)) return false;
        } else {
            if (kind==0) std::memcpy(dst,src,n);
            else std::memset(dst,*src,n);
            if (ZSTD_isError(ZSTD_insertBlock(ctx,dst,n))) return false;
        }
        if (n>file.size-last) return false;
        last+=n;
        ended=(v&1)!=0;
        if (ended && (last!=file.size || cursor+4*header.checksumFlag!=file.stored)) return false;
        if (!ended && last>=span && last/span!=(last-n)/span) {
            auto& points=journal.by_file[file.offset];
            U slot=journal.end;
            if (journal.checkpoints<2048 && !points.count(last) && header.windowSize &&
                journal.append(output.data()+(last-first-header.windowSize),header.windowSize)) {
                ++journal.checkpoints;
                Point& p=points[last];
                p.input=cursor; p.output=last; p.slot=slot;
                p.tables.save(*ctx);
            }
        }
        return true;
    }
    bool read(U pos,uint8_t* dst,size_t len) {
        auto it=journal.by_file.find(file.offset);
        const Point* p=nullptr;
        if (it!=journal.by_file.end()) {
            auto next=it->second.upper_bound(pos);
            if (next!=it->second.begin()) p=&std::prev(next)->second;
        }
        if ((pos<first || (p && p->output>last)) && !reset(p)) return false;
        while (len) {
            while (last<=pos) if (!step()) return false;
            auto n=std::min<U>(last-pos,len);
            std::memcpy(dst,output.data()+(pos-first),n);
            pos+=n; dst+=n; len-=n;
        }
        if (pos==file.size) while (!ended) if (!step()) return false;
        return true;
    }
};
}
struct Reader::Impl {
    int fd;
    std::mutex guard;
    Journal journal;
    std::list<Stream> streams;
};
Reader::Reader(int fd,const std::string& scratch):p(std::make_unique<Impl>()) {
    p->fd=fd; p->journal.name=scratch;
}
Reader::~Reader()=default;
uint64_t Reader::scratch_bytes() const {
    std::lock_guard lock(p->guard);
    return p->journal.end;
}
bool Reader::read(const Entry& e,U pos,void* out,size_t len) {
    if (pos>e.size || len>e.size-pos || (!out && len)) return false;
    if (!len) return true;
    if (!e.codec) return fetch(p->fd,e.offset+pos,out,len);
    if (e.codec!=1) return false;
    std::lock_guard lock(p->guard);
    auto& pool=p->streams;
    auto it=std::find_if(pool.begin(),pool.end(),[&](auto& i){
        return i.file.offset==e.offset && i.file.size==e.size && i.file.stored==e.stored;
    });
    if (it==pool.end()) {
        if (pool.size()>=6) pool.pop_back();
        pool.emplace_front(p->fd,e,p->journal);
        if (!pool.front().init()) { pool.pop_front(); return false; }
    } else pool.splice(pool.begin(),pool,it);
    if (pool.front().read(pos,static_cast<uint8_t*>(out),len)) return true;
    pool.pop_front();
    return false;
}
}
