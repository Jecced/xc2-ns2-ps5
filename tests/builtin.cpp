// SPDX-License-Identifier: GPL-3.0-or-later
#include "../engine/builtin.hpp"
#include <cassert>
#include <cstdlib>
using namespace xc::builtin;

int main() {
    Settings s;
    uint64_t x[32]{};
    auto valid=[](uint64_t,uint64_t){return true;};
    s.exp=4;
    s.money=8;
    x[0]=100;
    x[19]=10;
    apply(s,money_site,x,valid);
    assert(x[19]==10);
    s.ready=true;
    apply(s,money_site,x,valid);
    assert(x[19]==80 && s.money_hits==1 && s.exp_hits==0);
    x[19]=20;
    apply(s,exp_site,x,valid);
    assert(x[19]==80 && s.exp_hits==1);
    for (auto k:factors) {
        assert(increase(12,7,k)==7*k);
        assert(increase(50,0,k)==0 && increase(50,UINT32_MAX-1,k)==UINT32_MAX-1);
        assert(increase(cap-3,1,k)==std::min(k,3u));
        assert(increase(cap,8,k)==8 && increase(cap-2,10,k)==10);
    }
    assert(increase(5,400000000,16)==cap-5 && increase(55,20,7)==20);
    alignas(8) unsigned char actor[24]{};
    uint32_t hp=40,max_hp=50;
    std::memcpy(actor+16,&max_hp,4);
    std::memcpy(actor+20,&hp,4);
    x[8]=reinterpret_cast<uintptr_t>(actor);
    x[9]=hp;
    x[21]=60;
    uint64_t component[3]{},owner[32]{},party[23]{};
    uint64_t table=uintptr_t(party);
    component[1]=uintptr_t(owner);
    component[2]=x[8];
    x[20]=uintptr_t(component);
    party[2]=0x123400000001;
    party[12]=0x567800000002;
    party[22]=0x9abc00000003;
    owner[31]=party[2];
    auto hit=[&]{ apply(s,hp_site,x,valid,uintptr_t(&table)); };
    hit();
    assert(x[21]==60);
    s.protect=true;
    apply(s,hp_site,x,[](auto,auto){return false;},uintptr_t(&table));
    assert(x[21]==60 && s.unknown_hits==1);
    // 引用计数为 1 的敌人不得免伤。相同低位的旧句柄也不能命中。
    actor[8]=1;
    owner[31]=party[2]+(1ull<<32);
    hit();
    assert(x[21]==60 && s.outside_hits==1);
    owner[31]=party[2];
    actor[8]=2;
    x[9]=0;
    hit();
    assert(x[21]==60);
    x[9]=hp;
    for (unsigned index:{2u,12u,22u}) {
        owner[31]=party[index];
        x[21]=60;
        hit();
        assert(x[21]==0 && x[9]==hp);
    }
    assert(s.protected_hits==3);
    x[21]=10;
    party[22]=0;
    hit();
    assert(x[21]==10 && s.outside_hits==2);
    owner[31]=0;hit();
    owner[31]=party[22]=UINT64_MAX;hit();
    owner[31]=party[12];
    component[2]=0;hit();
    component[2]=x[8];
    for (auto bad:{uint64_t(0),uintptr_t(owner)+1,UINT64_MAX-7}) {
        component[1]=bad; hit();
    }
    component[1]=uintptr_t(owner);
    apply(s,hp_site,x,[&](auto addr,auto){return addr!=uintptr_t(party+12);},uintptr_t(&table));
    assert(x[21]==10 && s.protected_hits==3 && s.unknown_hits==8);
    hit();
    assert(x[21]==0 && s.protected_hits==4);
    // 正向、负向、未开启、接近上限、原本已超过上限的输入分别验证。
    for (unsigned factor:factors) {
        s.trust=factor;
        s.wp=factor;
        for (auto delta:{0u,37u,UINT32_MAX-3}) {
            x[0]=50;x[20]=delta;x[8]=30;x[9]=200;x[19]=delta;
            apply(s,trust_site,x,valid);
            apply(s,wp_site,x,valid);
            unsigned expected=delta==37 ? 37*factor : delta;
            assert(x[20]==expected && x[19]==expected && x[0]==50 && x[8]==30 && x[9]==200);
        }
    }
    assert(s.trust_hits==4 && s.wp_hits==4);
    x[0]=trust_cap-4;x[20]=2;
    apply(s,trust_site,x,valid);
    assert(x[20]==4);
    x[20]=9;
    apply(s,trust_site,x,valid);
    assert(x[20]==9);
    x[8]=wp_cap-1;x[9]=INT32_MAX-2;x[19]=wp_cap-1;
    apply(s,wp_site,x,valid);
    assert(x[19]==wp_cap && x[19]+x[9]<UINT32_MAX);
    alignas(8) uint32_t drop[34]{};
    auto* info=drop+30;
    x[22]=reinterpret_cast<uintptr_t>(drop);
    x[0]=info[1]=123;
    x[1]=1;
    info[0]=0x97;
    auto record=[&](uint64_t at,uint64_t size) {
        return at==reinterpret_cast<uintptr_t>(info) && size==16;
    };
    apply(s,pickup_site,x,record);
    assert(x[1]==1 && !s.pickup_hits);
    s.pickup=4;
    apply(s,pickup_site,x,[](auto,auto){return false;});
    assert(x[1]==1 && !s.pickup_hits);
    for (unsigned table=0x96;table<=0xa8;++table) {
        info[0]=table;x[1]=1;
        const bool ok=table==0x97 || table==0x98 || table==0x99 || table==0xa5 || table==0xa6;
        apply(s,pickup_site,x,record);
        assert(x[1]==(ok?4:1) && x[0]==123);
    }
    info[0]=0x97;
    for (auto index:{1,2,3}) {
        x[1]=1;++info[index];
        apply(s,pickup_site,x,record);
        assert(x[1]==1);
        --info[index];
    }
    x[1]=3;
    apply(s,pickup_site,x,record);
    assert(x[1]==3);
    x[1]=1;
    const uint64_t original=x[22];
    for (uint64_t bad:{uint64_t(0),original+1,UINT64_MAX-7}) {
        x[22]=bad;
        apply(s,pickup_site,x,[](auto,auto){std::abort();return true;});
    }
    assert(x[1]==1 && s.pickup_hits==5);
    x[22]=original;
    s.ready=false;
    x[0]=123;x[20]=7;x[19]=4;
    for (auto site:{trust_site,wp_site,pickup_site}) apply(s,site,x,record);
    assert(x[20]==7 && x[19]==4 && x[1]==1);
    s.reset();
    assert(!s.protect && s.exp==1 && s.money==1 && s.trust==1 && s.wp==1 && s.pickup==1);
}
