// SPDX-License-Identifier: GPL-3.0-or-later
// NUP v1 明文容器。字段布局参照 nxrt/src/loader/nup.cpp。
#include "pack.hpp"
#include <algorithm>
#include <cerrno>
#include <cstring>
#include <sys/stat.h>
#include <unistd.h>

namespace xc::pack {
bool fetch(int fd,uint64_t offset,void* dst,size_t count) {
    auto* p=static_cast<uint8_t*>(dst);
    while (count) {
        auto n=pread(fd,p,std::min<size_t>(count,1<<24),offset);
        if (n<0 && errno==EINTR) continue;
        if (n<=0) return false;
        p+=n; count-=n; offset+=n;
    }
    return true;
}
namespace {
using U=uint64_t;
unsigned u32(const uint8_t* p) { uint32_t v; std::memcpy(&v,p,4); return v; }
U u64(const uint8_t* p) { U v; std::memcpy(&v,p,8); return v; }
struct Table {
    std::vector<uint8_t> b, seen;
    U dirs,files,da,fa,ca,pool,strings,limit,data;
    bool walk(unsigned id,Tree& tree,const std::string& prefix,unsigned depth=0,
              std::array<uint8_t,64>* archive_id=nullptr) {
        if (depth>64 || id>=dirs || seen[id]++) return false;
        auto d=b.data()+da+24ull*id;
        U i=u32(d+8), end=i+u32(d+12);
        if (end>(pool-ca)/4) return false;
        for (;i<end;++i) {
            U k=u32(b.data()+ca+i*4);
            if (k>=dirs+files) return false;
            auto p=b.data()+(k<dirs ? da+k*24 : fa+(k-dirs)*80);
            U start=u32(p),len=u32(p+4);
            if (!len || len>255 || start+len>strings || prefix.size()+len>766) return false;
            std::string s(reinterpret_cast<const char*>(b.data()+pool+start),len);
            if (s=="." || s==".." || s.find_first_of("/\\:")!=s.npos || s.find('\0')!=s.npos) return false;
            if (k<dirs) {
                if (!walk(k,tree,prefix+s+"/",depth+1)) return false;
                continue;
            }
            Entry e{u64(p+8),u64(p+16),u64(p+24),p[64],u64(p+32)};
            if (seen[k]++ || e.codec>1 || e.size>64ull<<30 || e.offset>limit ||
                e.stored>limit-e.offset || (e.stored && e.offset<data) ||
                (!e.codec && e.size!=e.stored) || (e.codec && !e.stored) ||
                !tree.emplace(prefix+s,e).second) return false;
            if (archive_id && (s=="bf2.arh" || s=="bf2.ard"))
                std::memcpy(archive_id->data()+(s=="bf2.arh"?0:32),p+32,32);
        }
        return true;
    }
};
}
bool parse(int fd,Index& result) {
    uint8_t h[128];
    struct stat st{};
    if (fstat(fd,&st) || st.st_size<128 || !fetch(fd,0,h,sizeof h) ||
        std::memcmp(h,"NUP\x01",4) || u32(h+76) || u64(h+64)!=U(st.st_size)) return false;
    U start=u64(h+8), n=u64(h+16);
    if (start<128 || start>U(st.st_size) || n<48 || n>64u<<20 || n>U(st.st_size)-start) return false;
    Table t{};
    t.limit=st.st_size; t.data=start+n;
    t.b.resize(n);
    auto b=t.b.data();
    if (!fetch(fd,start,b,n) || std::memcmp(b,"TOC\x01",4)) return false;
    U count=u32(b+4);
    t.dirs=u64(b+8); t.files=u64(b+16); t.pool=u64(b+24); t.strings=u64(b+32);
    if (count>4096 || t.dirs>n/24 || t.files>n/80 || t.dirs+t.files>500000) return false;
    t.da=48+64*count; t.fa=t.da+24*t.dirs; t.ca=t.fa+80*t.files;
    if (t.pool<t.ca || (t.pool-t.ca)%4 || t.pool>n || t.strings>n-t.pool) return false;
    t.seen.resize(t.dirs+t.files);
    Index fresh;
    for (U i=0;i<count;++i) {
        auto p=b+48+64*i;
        U id=u64(p);
        if (id==0x0400e95004038001ull && p[24]<=1 && u32(p+20)==1114112) {
            if (fresh.images.count(0) || !t.walk(u32(p+12),fresh.modules,"") ||
                !t.walk(u32(p+16),fresh.images[0],"",0,&fresh.archive_id)) return false;
        } else if (p[24]==2 && (id>>12)==(0x0100e95004039000ull>>12) &&
                   id!=0x0100e95004039062ull && u32(p+16)!=0xffffffffu) {
            if (fresh.images.count(id) || !t.walk(u32(p+16),fresh.images[id],"")) return false;
        }
    }
    if (!fresh.images[0].count("bf2.ard") || !fresh.images[0].count("bf2.arh")) return false;
    for (auto name:{"rtld","main","subsdk0","subsdk1","subsdk2","subsdk3","sdk"}) {
        auto it=fresh.modules.find(name);
        if (it==fresh.modules.end() || !it->second.size || it->second.size>128u<<20) return false;
    }
    result=std::move(fresh);
    return true;
}
}
