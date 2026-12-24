// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <cstring>
#include <vector>
namespace xc::fixture {
using Bytes=std::vector<uint8_t>;
constexpr size_t toc=128, pkg=toc+48, dir=pkg+64, files=dir+48, child=files+80*9, pool=child+9*4;
template<typename T> void put(Bytes& b,size_t at,T v) {
    std::memcpy(&b.at(at),&v,sizeof v);
}
inline Bytes fixture() {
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
}
