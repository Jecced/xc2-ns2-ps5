// SPDX-License-Identifier: GPL-3.0-or-later
#include "../engine/scene_table.hpp"
#include <cassert>
#include <array>
#include <unordered_map>
#include <limits>
#include <sys/mman.h>
#include <unistd.h>
using namespace xc::ps5::scene_table;

int main() {
    struct Unit { uint16_t mask; };
    std::unordered_map<uint64_t,Unit> units;
    constexpr uint64_t page=4096,unit=65536,limit=4*unit;
    alignas(65536) static unsigned char buffer[limit]{};
    const auto start=reinterpret_cast<uint64_t>(buffer);
    const auto inside=[&](uint64_t a){return start<=a && a<start+limit;};
    const auto live=[&](uint64_t a,uint64_t len){return mapped(units,start,start+limit,a,len);};
    units[start]={65535};
    units[start+unit]={65535};
    assert(live(start+1,page));
    assert(!live(start-1,1) && !live(start+limit,1));
    assert(!live(start,0) && !live(start+1,std::numeric_limits<uint64_t>::max()));
    assert(live(start+unit-1,2));
    units[start+unit].mask=65534;
    assert(!live(start+unit-1,2));
    units[start+unit].mask=65535;
    const auto owner=start+128,data=start+unit,table=data+96,root=data+2*page;
    auto put=[](uint64_t a,auto v){std::memcpy(reinterpret_cast<void*>(a),&v,sizeof v);};
    auto prepare=[&]{return probe(owner,0,nullptr,inside,live);};
    uint32_t fields[3]{};
    put(owner+344,data); put(owner+508,7u);
    put(data+12,96u); put(table,7u); put(table+12,static_cast<int32_t>(root-data));
    put(root+24,500u); put(root+28,700u); put(root+32,0x00020003u);
    put(owner+368,root);
    assert(prepare()==Result::ready);
    assert(probe(owner,root,fields,inside,live)==Result::ready);
    assert(fields[0]==500 && fields[1]==700 && fields[2]==0x00020003);
    // 让节点数量落入无权限的下一页，真实读操作会收到与主机相同的 SIGSEGV。
    const auto gone=root+page;
    assert(sysconf(_SC_PAGESIZE)==page);
    assert(mprotect(reinterpret_cast<void*>(gone),page,PROT_NONE)==0);
    units[data].mask&=~(1u<<3);
    const auto stale=gone-32;
    put(owner+368,stale);
    assert(probe(owner,stale,fields,inside,live)==Result::pending);
    assert(fields[2]==0x00020003);
    put(table,8u);
    assert(prepare()==Result::pending && read<uint64_t>(owner+368)==stale);
    put(table,7u);
    assert(prepare()==Result::rebound && read<uint64_t>(owner+368)==root);
    assert(prepare()==Result::ready);
    put(root+28,3u*4096-4);
    assert(prepare()==Result::pending);
    put(root+28,700u);
    put(root+24,3u*4096-4);
    assert(prepare()==Result::pending);
    put(root+24,500u);
    assert(prepare()==Result::ready);
    put(owner+368,stale);
    put(data+12,0u);
    assert(prepare()==Result::pending);
    put(owner+140,uint8_t(8));
    assert(prepare()==Result::original);
    put(owner+140,uint8_t(0));
    assert(mprotect(reinterpret_cast<void*>(gone),page,PROT_READ|PROT_WRITE)==0);
    units[data].mask=65535;
    assert(prepare()==Result::ready);
    assert(probe(owner,stale,fields,inside,live)==Result::ready);
    assert(fields[2]==0);
}
