// SPDX-License-Identifier: GPL-3.0-or-later
// 完全合成的目录和数据区，不依赖游戏、主机或网络。
#include "../engine/pack.hpp"
#include "../engine/block_crc.hpp"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <unistd.h>
#include <vector>
namespace {
using Bytes=std::vector<uint8_t>;
constexpr size_t toc=128, pkg=toc+48, dir=pkg+64, files=dir+48, child=files+80*9, pool=child+9*4;
template<typename T> void put(Bytes& b,size_t at,T v) {
    std::memcpy(&b.at(at),&v,sizeof v);
}
Bytes fixture() {
    Bytes b(pool+160,0);
    std::memcpy(b.data(),"NUP\x01",4);
    std::memcpy(b.data()+toc,"TOC\x01",4);
    put(b,8,uint64_t(toc)); put(b,16,uint64_t(b.size()-toc-16)); put(b,64,uint64_t(b.size()));
    put(b,toc+4,1u); put(b,toc+8,2ull); put(b,toc+16,9ull);
    put(b,toc+24,uint64_t(pool-toc)); put(b,toc+32,144ull);
    put(b,pkg,0x0400e95004038001ull); put(b,pkg+16,1u); put(b,pkg+20,1114112u);
    put(b,dir+12,7u); put(b,dir+24+8,7u); put(b,dir+24+12,2u);
    unsigned i=0;
    for (auto s:{"main","sdk","rtld","subsdk0","subsdk1","subsdk2","subsdk3","bf2.ard","bf2.arh"}) {
        size_t rec=files+i*80;
        std::memcpy(b.data()+pool+i*16,s,std::strlen(s));
        put(b,rec,i*16); put(b,rec+4,unsigned(std::strlen(s)));
        put(b,rec+8,1ull); put(b,rec+16,uint64_t(b.size()-1-i)); put(b,rec+24,1ull);
        put(b,child+i*4,i+2); ++i;
    }
    return b;
}
bool check(const Bytes& b,xc::pack::Index& result) {
    FILE* f=std::tmpfile();
    assert(f && std::fwrite(b.data(),1,b.size(),f)==b.size() && std::fflush(f)==0);
    bool ok=xc::pack::parse(fileno(f),result);
    std::fclose(f);
    return ok;
}
}
int main() {
    xc::pack::Index index;
    assert(check(fixture(),index));
    auto identified=fixture();
    put(identified,files+7*80+32,uint8_t(17));
    put(identified,files+8*80+63,uint8_t(42));
    assert(check(identified,index));
    assert(index.archive_id[32]==17 && index.archive_id[31]==42);
    assert(index.archive_id[0]==0 && index.archive_id[63]==0);
    auto reject=[&](size_t pos,auto value) {
        auto b=fixture();
        put(b,pos,value);
        assert(!check(b,index));
        assert(index.modules.size()==7 && index.images.at(0).size()==2);
    };
    reject(0,0u);
    reject(8,~0ull);
    reject(16,~0ull);
    reject(64,1ull);
    reject(toc+24,~0ull);
    reject(pkg+20,0u);
    reject(dir+8,0xffffffffu);
    reject(child,0u);
    reject(child+4,2u);
    reject(files+16,~0ull);
    reject(files+24,0ull);
    reject(files+64,uint8_t(2));
    reject(pool,uint8_t('/'));
    // 构造只有一条尾块记录的分块主归档，检查包头、目录、索引和物理范围。
    auto b=fixture();
    const size_t base=b.size(),rec=files+7*80;
    b.resize(base+49);
    std::memcpy(b.data(),"XCP\1",4);
    put(b,64,uint64_t(b.size()));
    put(b,rec+64,uint8_t(2)); put(b,rec+16,uint64_t(base)); put(b,rec+24,49ull);
    put(b,96,xc::pack::block_crc(b.data()+toc,base-16-toc));
    std::memcpy(b.data()+base,"XCB1",4);
    put(b,base+4,uint32_t(xc::pack::chunk_size)); put(b,base+8,1u);
    put(b,base+16,1ull); put(b,base+24,49ull);
    put(b,base+32,48ull); put(b,base+40,1u);
    put(b,base+12,xc::pack::block_crc(b.data()+base+32,16));
    assert(check(b,index) && index.images.at(0).at("bf2.ard").chunks->size()==1);
    for (auto off:{size_t(96),base,base+4,base+8,base+12,base+16,base+24,base+32}) {
        b[off]^=1;
        assert(!check(b,index));
        b[off]^=1;
    }
    for (auto off:{base+32,base+40}) {
        auto bad=b;
        ++bad[off];
        put(bad,base+12,xc::pack::block_crc(bad.data()+base+32,16));
        assert(!check(bad,index));
    }
}
