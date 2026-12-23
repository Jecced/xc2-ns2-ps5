// SPDX-License-Identifier: GPL-3.0-or-later
// 用 NUP v1 文件记录的 SHA-256 逐条验证运行时输出。只读输入，无需目录版。
#include "seek.hpp"
#include <openssl/evp.h>
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <memory>
#include <tuple>
#include <unistd.h>

namespace {
using namespace xc::pack;
using U=uint64_t;
using Hash=std::array<uint8_t,32>;
using Extent=std::tuple<U,U,U,unsigned>;
template<class V> V get(const uint8_t* src) {
    V v;
    std::memcpy(&v,src,sizeof v);
    return v;
}
int verify(int fd) {
    Index cat;
    if (!parse(fd,cat)) return 2;
    uint8_t sb[128];
    if (!fetch(fd,0,sb,sizeof sb)) return 3;
    U size=get<U>(sb+16);
    if (size<48 || size>64u<<20) return 4;
    std::vector<uint8_t> toc(size);
    if (!fetch(fd,get<U>(sb+8),toc.data(),toc.size())) return 5;
    auto b=toc.data();
    U count=get<uint32_t>(b+4), dirs=get<U>(b+8), files=get<U>(b+16);
    if (count>size/64 || dirs>size/24 || files>size/80) return 6;
    U start=48+count*64+dirs*24;
    if (start+files*80>size) return 7;
    // 共享同一存储区的别名仍需逐条核验。
    std::multimap<Extent,Hash> expected;
    for (U j=0;j<files;++j) {
        auto p=b+start+80*j;
        expected.emplace(Extent{get<U>(p+16),get<U>(p+8),get<U>(p+24),p[64]},get<Hash>(p+32));
    }
    std::vector<Entry> list;
    auto collect=[&](const Tree& tree) {
        for (auto& pair:tree) list.push_back(pair.second);
    };
    collect(cat.modules);
    for (auto& pair:cat.images) collect(pair.second);
    if (list.size()!=files) return 8;
    std::sort(list.begin(),list.end(),[](auto& a,auto& c){return a.offset<c.offset;});
    Reader reader(fd,"");
    std::vector<uint8_t> buf(1<<20);
    std::unique_ptr<EVP_MD_CTX,decltype(&EVP_MD_CTX_free)> md(EVP_MD_CTX_new(),EVP_MD_CTX_free);
    U total=0,done=0,compressed=0,next=1ull<<32;
    for (auto& e:list) {
        auto i=expected.find(Extent{e.offset,e.size,e.stored,e.codec});
        if (i==expected.end() || !md || EVP_DigestInit_ex(md.get(),EVP_sha256(),nullptr)!=1) return 9;
        for (U pos=0;pos<e.size;) {
            size_t len=std::min<U>(buf.size(),e.size-pos);
            if (!reader.read(e,pos,buf.data(),len) || EVP_DigestUpdate(md.get(),buf.data(),len)!=1) {
                std::fprintf(stderr,"read error entry=%llu pos=%llu\n",(unsigned long long)done,(unsigned long long)pos);
                return 10;
            }
            pos+=len;
            total+=len;
            if (total>=next) {
                std::printf("processed=%llu MiB\n",(unsigned long long)(total>>20));
                std::fflush(stdout);
                next+=1ull<<32;
            }
        }
        Hash actual{};
        unsigned len=0;
        if (EVP_DigestFinal_ex(md.get(),actual.data(),&len)!=1 || len!=actual.size() || actual!=i->second) {
            std::fprintf(stderr,"digest error entry=%llu offset=%llu\n",(unsigned long long)done,(unsigned long long)e.offset);
            return 11;
        }
        expected.erase(i);
        compressed+=e.codec;
        ++done;
    }
    if (!expected.empty() || reader.scratch_bytes()) return 12;
    std::printf("PASS entries=%llu compressed=%llu bytes=%llu\n",
        (unsigned long long)done,(unsigned long long)compressed,(unsigned long long)total);
    return 0;
}
}
int main(int argc,char** argv) {
    if (argc!=2) return 1;
    int fd=open(argv[1],O_RDONLY);
    if (fd<0) return 1;
    int rc=verify(fd);
    close(fd);
    return rc;
}
