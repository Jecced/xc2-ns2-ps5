// SPDX-License-Identifier: GPL-3.0-or-later
#include "../engine/builtin.hpp"
#include <cassert>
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
    actor[8]=1;
    apply(s,hp_site,x,valid);
    assert(x[21]==60);
    s.protect=true;
    apply(s,hp_site,x,[](auto,auto){return false;});
    assert(x[21]==60);
    actor[8]=2;
    apply(s,hp_site,x,valid);
    assert(x[21]==60);
    actor[8]=1;
    x[9]=0;
    apply(s,hp_site,x,valid);
    assert(x[21]==60);
    x[9]=hp;
    apply(s,hp_site,x,valid);
    assert(x[21]==0 && s.protected_hits==1 && x[9]==hp);
    x[21]=10;
    apply(s,hp_site,x,valid);
    assert(x[21]==0 && s.protected_hits==2);
    s.reset();
    assert(!s.protect && s.exp==1 && s.money==1);
}
