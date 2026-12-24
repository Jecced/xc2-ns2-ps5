// SPDX-License-Identifier: GPL-3.0-or-later
// 将上游 tools/shader/cache/extract_embedded.py 的归档、NDSR 和主程序规则移植到主机。
// 按顺序消费 NUP，不落地 15 GB 的 bf2.ard 或上万份小文件。
#include "shader_sources.hpp"
#include "package.hpp"
#include "module_bind.hpp"
#define MINIZ_NO_STDIO
#define MINIZ_NO_ARCHIVE_APIS
#define MINIZ_NO_ZLIB_COMPATIBLE_NAMES
#include "miniz.h"
#include <algorithm>
#include <cstring>
#include <set>
#include <unordered_set>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <cstdio>
#include <cstdlib>
namespace nxrt {
bool xc_lz4(const uint8_t*,size_t,uint8_t*,size_t);
namespace nvn::be { std::string shader_hash(const uint8_t*,uint32_t); }
}

namespace xc::shaders {
namespace {
using Bytes=std::vector<uint8_t>;
uint32_t word(const uint8_t* p) { uint32_t v; std::memcpy(&v,p,4); return v; }
struct Gather {
    Stats& stats;
    std::vector<Program>& programs;
    Sink sink;
    void* ctx;
    std::unordered_set<uint64_t> seen;
    std::set<Program> paired;
    struct Stage { unsigned type; uint64_t key; };
    std::vector<Stage> stages;
    void pair() {
        for(size_t i=0;i+1<stages.size();) {
            auto a=stages[i],b=stages[i+1];
            Program p{};
            if(!a.type && b.type==2 && i+2<stages.size() && stages[i+2].type==1) {
                p={a.key,stages[i+2].key,b.key}; i+=3;
            } else if(!a.type && b.type==1) { p={a.key,b.key,0}; i+=2; }
            else if(a.type==1 && !b.type) { p={b.key,a.key,0}; i+=2; }
            else { ++i; continue; }
            if(paired.insert(p).second) programs.push_back(p);
        }
        stages.clear();
    }
    bool emit(const uint8_t* code,unsigned len,const uint8_t* ctrl,size_t n) {
        auto hex=nxrt::nvn::be::shader_hash(code,len);
        if(hex.size()!=16) return false;
        uint64_t key=std::strtoull(hex.c_str(),nullptr,16);
        stages.push_back({word(ctrl+0x56)&65535,key});
        if(!seen.insert(key).second) return true;
        if(++stats.distinct>16384) return false;
        uint8_t padded[216]{};
        std::memcpy(padded,ctrl,n);
        return !sink || sink(key,code,len,padded,ctx);
    }
    bool record(const Bytes& data,bool main) {
        size_t n=data.size(),first=n,last=0;
        auto d=data.data();
        for(size_t i=0;i+208<=n;) {
            auto hit=static_cast<const uint8_t*>(std::memchr(d+i,0x34,n-i-207));
            if(!hit) break;
            i=hit-d;
            auto size=[&](size_t pos)->size_t {
                if(pos+208>n || word(d+pos)!=0x98761234 || word(d+pos+4)!=201) return 0;
                unsigned v=main?word(d+pos+48):216;
                return (v==216 || (main && v==208)) && pos+v<=n?v:0;
            };
            size_t stride=size(i);
            if(!stride) { ++i; continue; }
            first=std::min(first,i);
            size_t start=i;
            do { i+=stride; } while((stride=size(i))!=0);
            last=i;
            size_t pos=(i+4095)&~size_t(4095);
            if(main) {
                pos=i;
                while(pos<n && !d[pos]) ++pos;
                pos&=~size_t(31);
            }
            for(size_t j=start;j<i;j+=size(j)) {
                size_t len=word(d+j+68);
                if(!len || pos+len>n) break;
                if(!emit(d+pos,len,d+j,size(j))) return false;
                if(main) ++stats.embedded;
                pos+=(len+255)&~size_t(255);
            }
            pair();
        }
        if(!main && last && !std::memcmp(d,"NDSR",4)) {
            for(size_t k=0;k+16<n;k+=4) {
                size_t ctrl=word(d+k),pos=word(d+k+8),len=word(d+k+12)>>4;
                if(ctrl<first || ctrl>=last || ctrl+216>n || !pos || pos>=first || !len || pos+len>n) continue;
                if(!emit(d+pos,len,d+ctrl,216)) return false;
            }
            pair();
        }
        return true;
    }
};
}
bool scan(std::atomic<unsigned>& progress,const std::atomic<unsigned>& stop,Stats& stats,
          std::vector<Program>& programs,Sink sink,void* context) {
    stats={};
    programs.clear();
    if(stop || !pack::active()) return false;
    Gather g{stats,programs,sink,context,{},{},{}};
    const auto& archive=pack::catalog().images.at(0).at("bf2.ard");
    constexpr size_t chunk=4u<<20;
    Bytes buf,raw;
    size_t i=0;
    for(uint64_t read=0;read<archive.size;) {
        if(stop) return false;
        if(i) { buf.erase(buf.begin(),buf.begin()+i); i=0; }
        size_t pre=buf.size(),more=std::min<uint64_t>(chunk,archive.size-read);
        buf.resize(pre+more);
        if(!pack::read_linear(archive,read,buf.data()+pre,more)) return false;
        read+=more;
        progress=unsigned(99*read/archive.size);
        while(i+48<=buf.size()) {
            auto d=buf.data()+i;
            if(word(d)!=0x31636278) {
                auto p=static_cast<uint8_t*>(std::memchr(d+1,'x',buf.size()-i-1));
                i=p?size_t(p-buf.data()):buf.size(); continue;
            }
            unsigned unc=word(d+8),len=word(d+12);
            if(word(d+4)!=1 || !unc || unc>32u<<20 || !len || len>16u<<20) { ++i; continue; }
            if(i+48+len>buf.size()) break;
            raw.resize(unc);
            mz_ulong out=unc;
            if(mz_uncompress(raw.data(),&out,d+48,len)!=MZ_OK || out!=unc) { ++i; continue; }
            if(!g.record(raw,false)) return false;
            ++stats.records;
            i+=48+len;
            if(stop) return false;
        }
    }
    Bytes main;
    if(!pack::module("main",main) || !boot::compatible(0,main)) return false;
    auto d=main.data();
    size_t off=word(d+32),unc=word(d+40),len=word(d+100);
    if(!(word(d+12)&2) || off+len>main.size() || unc>(32u<<20) || !unc) return false;
    raw.resize(unc);
    if(!nxrt::xc_lz4(d+off,len,raw.data(),unc) || !g.record(raw,true)) return false;
    progress=100;
    return !stop && stats.records==75646 && stats.embedded==6 && stats.distinct==12159 && programs.size()==10877;
}
bool existing_programs(const std::string& path) {
    int fd=open(path.c_str(),O_RDONLY|O_NOFOLLOW|O_NONBLOCK);
    if(fd<0) return false;
    struct stat st{};
    uint32_t h[4]{};
    bool ok=!fstat(fd,&st) && S_ISREG(st.st_mode) && pack::fetch(fd,0,h,sizeof h) &&
        !std::memcmp(h,"MPRPRG01",8) && h[2]==10877 && h[3]==0 &&
        size_t(st.st_size)==16+h[2]*sizeof(Program);
    close(fd);
    return ok;
}
bool write_programs(const std::string& path,const std::vector<Program>& programs) {
    if(programs.size()!=10877) return false;
    auto tmp=path+".tmp-"+std::to_string(getpid());
    auto f=std::fopen(tmp.c_str(),"wbx");
    if(!f) return false;
    uint32_t n[2]={uint32_t(programs.size()),0};
    static_assert(sizeof(Program)==24);
    bool ok=std::fwrite("MPRPRG01",8,1,f)==1 && std::fwrite(n,sizeof n,1,f)==1 &&
        std::fwrite(programs.data(),sizeof(Program),programs.size(),f)==programs.size() &&
        !std::fflush(f) && !fsync(fileno(f));
    if(!std::fclose(f) && ok && !std::rename(tmp.c_str(),path.c_str())) return true;
    unlink(tmp.c_str());
    return false;
}
}
