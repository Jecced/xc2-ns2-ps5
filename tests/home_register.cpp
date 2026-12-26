// SPDX-License-Identifier: GPL-3.0-or-later
#include "home_register.hpp"
#include <cassert>
#include <cstring>

namespace {
int init_result, submit_result, calls;
int init() { assert(calls++ == 0); return init_result; }
int submit(const char* title,const char* root,void* arg) {
    assert(calls++ == 1);
    assert(std::strcmp(title,"PPSA89202")==0 && std::strcmp(root,"/data/homebrew/")==0 && !arg);
    return submit_result;
}
int term() { assert(calls++ == 2); return 0; }
}
int main() {
    using namespace xc::art;
    for (int mask=0;mask<7;mask++) {
        const Service state{mask&1 ? init : nullptr,mask&2 ? submit : nullptr,mask&4 ? term : nullptr};
        assert(refresh(state)==service_missing && calls==0);
    }
    const Service full{init,submit,term};
    init_result=-7;
    assert(refresh(full)==-7 && calls==1);
    calls=0;
    init_result=0;
    submit_result=-2;
    assert(refresh(full)==-2 && calls==3);
    calls=0;
    submit_result=0;
    assert(refresh(full)==0 && calls==3);
}
