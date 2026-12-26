// SPDX-License-Identifier: GPL-3.0-or-later
// 固定版 Zstd 的单帧随机读取。检查点只在当前进程有效，绝不反序列化外部解码器状态。
#include "seek.hpp"
#include "boot_cache.hpp"
#include <algorithm>
#include <atomic>
#include <cerrno>
#include <condition_variable>
#include <cstring>
#include <fcntl.h>
#include <list>
#include <mutex>
#include <thread>
#include <unistd.h>
#define ZSTD_STATIC_LINKING_ONLY
#include "zstd.h"
#include "decompress/zstd_decompress_internal.h"
#include "chunk_reader.hpp"
#include "nup_index.hpp"
#include "nup_pages.hpp"

namespace xc::pack {
namespace {
using U=uint64_t;
using Bytes=std::vector<uint8_t>;
constexpr size_t MiB=1<<20, span=16*MiB, block=128*1024;

// 仅为长距离顺序解码预取下一段压缩数据。工作线程不访问解码器、定位点或来宾内存。
class Ahead {
    static constexpr size_t chunk=4*MiB;
    std::mutex guard;
    std::condition_variable cv;
    std::thread worker;
    Bytes next;
    int fd;
    U at=0;
    size_t count=0;
    bool pending=false,ok=false,stop=false;
    void run() {
        std::unique_lock lock(guard);
        for (;;) {
            cv.wait(lock,[&]{return pending || stop;});
            if (stop) return;
            lock.unlock();
            bool done=fetch(fd,at,next.data()+block,count);
            lock.lock();
            ok=done;
            pending=false;
            cv.notify_one();
        }
    }
public:
    explicit Ahead(int file):fd(file) {}
    ~Ahead() {
        if (!worker.joinable()) return;
        {
            std::lock_guard lock(guard);
            stop=true;
            cv.notify_one();
        }
        worker.join();
    }
    bool start(Bytes& input,U offset,U left) {
        if (left<chunk) return false;
        try {
            input.resize(chunk+block);
            next.resize(chunk+block);
            worker=std::thread([this]{run();});
        } catch (...) { return false; }
        request(offset,left);
        return true;
    }
    void request(U offset,U left) {
        std::lock_guard lock(guard);
        at=offset;
        count=std::min<U>(left,chunk);
        pending=count!=0;
        ok=false;
        cv.notify_one();
    }
    // 保留不足一个压缩块的尾部，使跨缓冲块仍能连续解码且不重复读盘。
    size_t take(Bytes& input,size_t begin,size_t tail) {
        std::unique_lock lock(guard);
        cv.wait(lock,[&]{return !pending;});
        if (!ok) return 0;
        if (tail) std::memcpy(next.data()+block-tail,input.data()+begin,tail);
        input.swap(next);
        return count;
    }
};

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
    bool from_package{};
    Tables tables;
    Bytes memory;
};
struct Journal {
    U capacity=0;
    std::string name;
    int fd=-1;
    U end=0;
    // 后台只建立稀疏内存定位点。前台实际访问的区间仍按 16 MiB 补充细定位点。
    std::atomic<U> memory{},spilled{};
    U fastHistory=0;
    static constexpr U sparseRam=16*MiB;
    std::atomic<U> referenced{};
    static constexpr U memoryLimit=256*MiB;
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
    ZSTD_DCtx* ctx=nullptr;
    ZSTD_frameHeader header{};
    Bytes input,output;
    size_t base=0;
    U buffered=0,available=0,cursor=0,first=0,last=0;
    bool ended=false;
    Tables temp;
    Stream(int f,const Entry& e,Journal& j):fd(f),file(e),journal(j),input(std::min<U>(MiB,e.stored)) {}
    ~Stream() { ZSTD_freeDCtx(ctx); }
    const uint8_t* peek(size_t n,Ahead* ahead=nullptr) {
        if (cursor>file.stored || n>file.stored-cursor || n>input.size()) return nullptr;
        if (cursor<buffered || cursor+n>buffered+available) {
            if (ahead) {
                const U end=buffered+available;
                if (cursor<buffered || cursor>end || end-cursor>block) return nullptr;
                const size_t tail=end-cursor;
                auto got=ahead->take(input,base+cursor-buffered,tail);
                if (!got) return nullptr;
                base=block-tail;
                buffered=cursor;
                available=tail+got;
                ahead->request(file.offset+end+got,file.stored-end-got);
            } else {
                base=0;
                buffered=cursor;
                available=std::min<U>(file.stored-cursor,MiB);
                if (!fetch(fd,file.offset+cursor,input.data(),available)) { available=0; return nullptr; }
            }
        }
        return input.data()+base+(cursor-buffered);
    }
    bool init() {
        // 构造函数中的 input 分配失败时不会调用 Stream 析构。对象构造完再取得解码器。
        ctx=ZSTD_createDCtx();
        if (!ctx) return false;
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
        if (p->from_package) {
            if (!file.blocks || !file.blocks->direct(fd,first,output.data(),header.windowSize,false) ||
                XXH64(output.data(),header.windowSize,file.tag)!=p->slot) return false;
        } else if (!p->memory.empty()) {
            if (p->memory.size()!=header.windowSize) return false;
            std::memcpy(output.data(),p->memory.data(),header.windowSize);
        } else if (!fetch(journal.fd,p->slot,output.data(),header.windowSize)) return false;
        return resume(header.windowSize,&p->tables);
    }
    bool step(Ahead* ahead=nullptr,U spacing=span) {
        if (ended) return false;
        auto h=peek(3,ahead);
        if (!h) return false;
        unsigned v=h[0]|(h[1]<<8)|(h[2]<<16);
        cursor+=3;
        size_t kind=(v>>1)&3, n=v>>3, payload=kind==1 ? 1 : n;
        if (kind==3 || n>header.blockSizeMax) return false;
        auto src=peek(payload,ahead);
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
        if (file.blocks && n) {
            file.blocks->note(last-n,cursor-payload,n,kind);
            if (ended) file.blocks->publish();
        }
        if (!ended && last>=spacing && last/spacing!=(last-n)/spacing) {
            auto& points=journal.by_file[file.offset];
            U slot=journal.end;
            if (journal.checkpoints<2048 && !points.count(last) && header.windowSize) {
                const auto* src=output.data()+(last-first-header.windowSize);
                Bytes saved;
                // 音频首批定位点优先保留在内存，避免播放期间同步写入大块历史窗口。
                const U budget=spacing>span ? (journal.fastHistory
                    ?std::min(journal.fastHistory,Journal::sparseRam):Journal::sparseRam) : journal.fastHistory;
                const bool direct=spacing>span && file.blocks &&
                    file.blocks->recoverable(last-header.windowSize,header.windowSize);
                if (direct) {
                    // 只存校验值。回读失败时绝不把错误字节送进解码器。
                    slot=XXH64(src,header.windowSize,file.tag);
                    journal.referenced+=header.windowSize;
                } else if (journal.memory+header.windowSize<=budget) {
                    saved.assign(src,src+header.windowSize);
                    journal.memory+=saved.size();
                } else {
                    if (!journal.append(src,header.windowSize)) return true;
                    journal.spilled+=header.windowSize;
                }
                ++journal.checkpoints;
                Point& p=points[last];
                p.from_package=direct;
                p.memory=std::move(saved);
                p.input=cursor; p.output=last; p.slot=slot;
                p.tables.save(*ctx);
            }
        }
        return true;
    }
    bool read(U pos,uint8_t* dst,size_t len,const std::atomic<unsigned>* interrupt=nullptr,
              bool sparse=false,std::atomic<U>* scanProgress=nullptr,bool minimal=false) {
        U spacing=span;
        if (sparse) {
            // 原包已有块表和足够临时空间时，缩短大归档的回放距离。
            // 逻辑窗口只用于选间距，常驻量和实际写盘量仍由各通道分别限制。
            spacing=2*span;
            const U logical=file.blocks && !journal.name.empty()
                ?std::clamp<U>(journal.capacity/2,Journal::memoryLimit,1024*MiB)
                :Journal::memoryLimit;
            while (file.size/spacing>logical/std::max<U>(1,header.windowSize))
                spacing*=2;
        }
        if (minimal || (scanProgress && !sparse)) spacing=UINT64_MAX;
        auto it=journal.by_file.find(file.offset);
        const Point* p=nullptr;
        if (it!=journal.by_file.end()) {
            auto next=it->second.upper_bound(pos);
            if (next!=it->second.begin()) p=&std::prev(next)->second;
        }
        if ((pos<first || (p && p->output>last)) && !reset(p)) {
            // 临时窗口不可用时重新从原包开始，不能继续用部分恢复的解码状态。
            if (!p || !reset(nullptr)) return false;
        }
        std::unique_ptr<Ahead> ahead;
        if (!minimal && pos>last && pos-last>=32*MiB && file.stored-cursor>=4*MiB) {
            if (cursor<buffered || cursor>buffered+available) { buffered=cursor; available=base=0; }
            const U end=buffered+available;
            ahead.reset(new(std::nothrow) Ahead(fd));
            if (ahead && !ahead->start(input,file.offset+end,file.stored-end)) ahead.reset();
        }
        while (len) {
            while (last<=pos) {
                if (interrupt && interrupt->load(std::memory_order_relaxed)) return true;
                if (!step(ahead.get(),spacing)) return false;
                if (scanProgress) scanProgress->store(last,std::memory_order_relaxed);
            }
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
    ChunkReader blocked;
    struct Page {
        Entry entry;
        U start;
        Bytes data;
    };
    std::mutex pages_guard;
    std::list<Page> pages;
    std::atomic<U> hits{};
    std::atomic<U> pressure{};
    int fd;
    unsigned limit=6;
    std::mutex guard;
    Journal journal;
    std::list<Stream> streams;
    std::atomic<unsigned> foreground{};
    std::condition_variable idle;
    bool stop=false;
    std::atomic<U> progress{};
    std::thread worker;
    ~Impl() {
        if (worker.joinable()) {
            ++foreground;
            {
                std::lock_guard lock(guard);
                stop=true;
            }
            idle.notify_all();
            worker.join();
        }
    }
};
Reader::Reader(int fd,const std::string& scratch,U budget,unsigned streams,U fastHistory):p(std::make_unique<Impl>()) {
    p->fd=fd; p->journal.name=scratch;
    p->journal.fastHistory=std::min(fastHistory,Journal::memoryLimit);
    p->journal.capacity=std::min<U>(budget,4ull<<30);
    p->limit=std::clamp(streams,1u,6u);
}
Reader::~Reader()=default;

// 从本身可独立解码的块开始读一个有界片段。只对已知布局使用，调用方还要检查结果。
// 独立解码器不向全量索引、启动热页和共享读取器写入任何中间状态。
bool Reader::section(const Entry& e,Segment s,U pos,void* out,size_t len,
                     const std::atomic<unsigned>& stop) const {
    constexpr U limit=32*MiB;
    if (p->fd<0 || stop || e.codec!=1 || !out || !len || s.start>=s.end || s.end>e.stored ||
        s.end-s.start>limit || pos<s.base || pos>e.size || len>e.size-pos ||
        pos-s.base>=limit || len>limit-(pos-s.base)) return false;
    Journal local{};
    Stream stream(p->fd,e,local);
    stream.file.blocks.reset();
    if (!stream.init() || s.start<stream.header.headerSize) return false;
    stream.file.stored=s.end;
    stream.cursor=s.start;
    stream.first=stream.last=s.base;
    return stream.read(pos,static_cast<uint8_t*>(out),len,&stop,false,nullptr,true) &&
           !stop && stream.cursor==s.end;
}
bool Reader::scan(const Entry& e,bool main,std::atomic<U>& progress,const std::atomic<unsigned>& stop) {
    if (!e.blocks || e.codec!=1 || !e.size || p->worker.joinable()) return false;
    std::lock_guard lock(p->guard);
    Stream s(p->fd,e,p->journal);
    uint8_t ignored{};
    if (!s.init() || !s.read(e.size-1,&ignored,1,&stop,main,&progress) || stop.load() ||
        !s.ended || s.last!=e.size || e.blocks->bytes()!=e.size) return false;
    if (main) p->progress=e.size;
    return true;
}
bool Reader::warm(const Entry& e,U limit,bool resume) {
    if (e.codec!=1 || limit<32*MiB || e.size<limit || p->worker.joinable()) return false;
    auto* state=p.get();
    try {
        state->worker=std::thread([state,e,limit,resume]{
            std::unique_lock lock(state->guard);
            auto& pool=state->streams;
            for (;;) {
                // 等待会释放读取锁。前台回读可能改变流位置，恢复时重新定位到最近检查点。
                state->idle.wait(lock,[&]{return state->stop || !state->foreground;});
                if (state->stop) return;
                auto it=std::find_if(pool.begin(),pool.end(),[&](auto& s){
                    return s.file.offset==e.offset && s.file.size==e.size && s.file.stored==e.stored;
                });
                try {
                    if (it==pool.end()) {
                        if (pool.size()>=state->limit) pool.pop_back();
                        pool.emplace_front(state->fd,e,state->journal);
                        if (!pool.front().init()) { pool.pop_front(); return; }
                    } else pool.splice(pool.begin(),pool,it);
                    auto& s=pool.front();
                    uint8_t ignored{};
                    if (s.last<limit && !s.read(limit-1,&ignored,1,&state->foreground,resume)) {
                        pool.pop_front();
                        return;
                    }
                    state->progress=std::max(state->progress.load(),s.last);
                    if (!resume || s.last>=limit || state->journal.end==state->journal.capacity) return;
                } catch (...) {
                    if (!pool.empty() && pool.front().file.offset==e.offset) pool.pop_front();
                    return;
                }
            }
        });
        return true;
    } catch (...) { return false; }
}
uint64_t Reader::warmed() const { return p->progress.load(); }
uint64_t Reader::referenced_history() const { return p->journal.referenced.load(); }
uint64_t Reader::page_hits() const { return p->hits.load(); }
uint64_t Reader::pressure_events() const { return p->pressure.load(); }
uint64_t Reader::resident_history() const { return p->journal.memory.load(); }
uint64_t Reader::spilled_history() const { return p->journal.spilled.load(); }
std::string Reader::chunk_stats() const { return p->blocked.stats(); }
bool Reader::grouped(const Entry& e,U pos,void* out,size_t len,BootCache* cache,NupPages* hot) try {
    if (pos>e.size || len>e.size-pos || (!out && len)) return false;
    if (!len) return true;
    if (e.codec==2) return p->blocked.read(p->fd,e,pos,out,len);
    if (e.blocks && e.blocks->direct(p->fd,pos,out,len)) return true;
    // 把启动缓存放到页填充处。不同线程或不同启动顺序中的相邻请求共用完整页。
    auto fill=[&](U at,void* data,size_t n) {
        if (cache && e.codec && cache->get(e,at,data,n)) return true;
        auto original=[&](U start,void* dst,size_t count) {
            // 混合区间整体未命中时，仍可能有独立的原文页无需等待解码器。
            if (e.blocks && (start!=pos || count!=len) && e.blocks->direct(p->fd,start,dst,count)) return true;
            return read(e,start,dst,count);
        };
        if (hot && e.blocks) {
            if (!hot->serve(e,at,data,n,original)) return false;
        } else if (!original(at,data,n)) return false;
        if (cache && e.codec) cache->remember(e,at,data,n);
        return true;
    };
    if (len>16384) return fill(pos,out,len);
    // 同组相邻小读合并为一次 64 KiB 读取。持锁填充，避免并发触发重复解码。
    constexpr size_t page=64*1024;
    auto* dst=static_cast<uint8_t*>(out);
    std::lock_guard lock(p->pages_guard);
    auto& pages=p->pages;
    while (len) {
        U start=pos-pos%page;
        auto it=std::find_if(pages.begin(),pages.end(),[&](const auto& v){
            const auto& a=v.entry;
            return v.start==start && a.offset==e.offset && a.size==e.size && a.stored==e.stored &&
                   a.tag==e.tag && a.codec==e.codec;
        });
        if (it==pages.end()) {
            size_t n=std::min<U>(page,e.size-start);
            // 先移出待替换的旧页。填充失败时丢弃它，不能让半页数据继续命中旧键。
            std::list<Impl::Page> pending;
            if (pages.size()==8) pending.splice(pending.begin(),pages,std::prev(pages.end()));
            else pending.emplace_front();
            auto& next=pending.front();
            next.entry=e;
            next.start=start;
            next.data.resize(n);
            if (!fill(start,next.data.data(),n)) return false;
            pages.splice(pages.begin(),pending);
        } else {
            pages.splice(pages.begin(),pages,it);
            ++p->hits;
        }
        auto& bytes=pages.front().data;
        auto at=static_cast<size_t>(pos-start);
        auto n=std::min(len,bytes.size()-at);
        std::memcpy(dst,bytes.data()+at,n);
        pos+=n; dst+=n; len-=n;
    }
    return true;
}
catch (const std::bad_alloc&) {
    // 可选页、索引或缓存写入失败，释放页锁后从原始偏移重读整个请求。
    ++p->pressure;
    if (e.codec!=1) return false;
    return read(e,pos,out,len);
}
uint64_t Reader::scratch_bytes() const {
    std::lock_guard lock(p->guard);
    return p->journal.end;
}
bool Reader::read(const Entry& e,U pos,void* out,size_t len) {
    if (pos>e.size || len>e.size-pos || (!out && len)) return false;
    if (!len) return true;
    if (!e.codec) return fetch(p->fd,e.offset+pos,out,len);
    if (e.codec==2) return p->blocked.read(p->fd,e,pos,out,len);
    if (e.codec!=1) return false;
    ++p->foreground;
    std::lock_guard lock(p->guard);
    struct Release {
        Impl& state;
        ~Release() { if (--state.foreground==0) state.idle.notify_one(); }
    } release{*p};
    auto& pool=p->streams;
    for (unsigned attempt=0;attempt<2;++attempt) {
        try {
            auto it=std::find_if(pool.begin(),pool.end(),[&](auto& i){
                return i.file.offset==e.offset && i.file.size==e.size && i.file.stored==e.stored;
            });
            if (it==pool.end()) {
                if (pool.size()>=p->limit) pool.pop_back();
                pool.emplace_front(p->fd,e,p->journal);
                if (!pool.front().init()) {
                    if (pool.front().ctx) { pool.pop_front(); return false; }
                    ++p->pressure;
                    pool.clear();
                    continue;
                }
            } else pool.splice(pool.begin(),pool,it);
            if (pool.front().read(pos,static_cast<uint8_t*>(out),len,nullptr,false,nullptr,attempt!=0)) return true;
            pool.pop_front();
            return false;
        } catch (const std::bad_alloc&) {
            // 不能复用初始化到一半或已推进游标的流。释放本通道，最多重试一次。
            ++p->pressure;
            pool.clear();
        }
    }
    return false;
}
}
