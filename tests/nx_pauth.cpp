// SPDX-License-Identifier: GPL-3.0-or-later
// 自制调用栈，不读取游戏代码或用户数据。
#include <cassert>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <csignal>
#include <thread>
#include <sys/wait.h>
#include <unistd.h>
extern "C" bool xc_pauth_init();
extern "C" uint64_t xc_pacibsp(uint64_t,uint64_t);
extern "C" uint64_t xc_autibsp(uint64_t,uint64_t);
extern "C" void xc_retab(uint64_t,uint64_t);
extern "C" uint64_t xc_pacia(uint64_t,uint64_t);
extern "C" uint64_t xc_autia(uint64_t,uint64_t);
extern "C" uint64_t xc_pacga(uint64_t,uint64_t);
extern "C" uint64_t xc_metadata_pc(uint64_t);

template<class Fn> static void rejects(Fn fn) {
    auto pid=fork();
    assert(pid>=0);
    if(!pid) {
        fn();
        _exit(0);
    }
    int status=0;
    assert(waitpid(pid,&status,0)==pid);
    assert(WIFSIGNALED(status) && WTERMSIG(status)==SIGABRT);
}
int main() {
    assert(xc_pauth_init() && xc_pauth_init());
    constexpr uint64_t lr=0x7100001000,sp=0x40000000;
    uint64_t saved[8]{};
    std::thread workers[8];
    for(unsigned i=0;i<8;i++) workers[i]=std::thread([&,i]{saved[i]=xc_pacibsp(lr,sp);});
    for(auto& worker:workers) worker.join();
    for(auto addr:saved) {
        assert(addr==saved[0] && xc_autibsp(addr,sp)==lr);
        xc_retab(addr,sp);
    }
    rejects([&]{xc_retab(saved[0]^(1ULL<<48),sp);});
    rejects([&]{xc_autibsp(saved[0]^(1ULL<<55),sp);});
    rejects([&]{xc_retab(xc_pacibsp(lr+1,sp),sp);});
    rejects([&]{xc_pacibsp(1ULL<<39,sp);});
    const auto signed_a=xc_pacia(lr,sp);
    assert(xc_autia(signed_a,sp)==lr);
    assert(xc_metadata_pc(lr)==lr && xc_metadata_pc(0)==0);
    assert(xc_metadata_pc(signed_a)==lr);
    assert(xc_metadata_pc(xc_pacibsp(lr+8,sp-32))==lr+8);
    rejects([&]{xc_metadata_pc(signed_a^(1ULL<<55));});
    rejects([&]{xc_metadata_pc(1ULL<<60);});
    rejects([&]{std::thread([]{xc_metadata_pc(1ULL<<60);}).join();});
    auto old=xc_pacia(lr,sp);
    if(old==lr) old=xc_pacia(lr+4,sp);
    assert(old>=(1ULL<<39));
    rejects([&]{std::thread([&]{xc_metadata_pc(old);}).join();});
    for(unsigned n=0;n<256;n++) xc_pacibsp(lr+0x100+4*n,sp);
    rejects([&]{xc_metadata_pc(old);});
    assert(xc_autia(signed_a,sp)==lr);
    rejects([&]{xc_autia(signed_a^(1ULL<<56),sp);});
    rejects([&]{xc_pacia(1ULL<<39,sp);});
    bool separate=false;
    for(unsigned i=0;i<4;i++) {
        const auto a=xc_pacia(lr+i*4,sp);
        if(a!=xc_pacibsp(lr+i*4,sp)) {
            rejects([&]{xc_autibsp(a,sp);});
            separate=true;
            break;
        }
    }
    assert(separate);
    auto tag=xc_pacga(UINT64_MAX,sp);
    assert(!(tag&UINT32_MAX) && tag==xc_pacga(UINT64_MAX,sp));
    std::thread([&]{assert(tag==xc_pacga(UINT64_MAX,sp) && xc_autia(signed_a,sp)==lr);}).join();
    // 用两个独立的栈帧检查错用 SP 的情况，避免单个截断认证码偶然相同。
    for(unsigned i=0;i<2;i++) {
        const auto frame=sp-32*i;
        if(xc_pacibsp(lr,frame)!=xc_pacibsp(lr,frame-16)) {
            rejects([&]{xc_autibsp(xc_pacibsp(lr,frame),frame-16);});
            break;
        }
        assert(i==0);
    }
    // 多轮复用和替换后，不同过程、栈帧和签名域的返回值仍与初次计算完全相同。
    for(unsigned i=0;i<8192;i++) {
        const auto frame=sp-16*(i%64),address=lr+4*i;
        const auto a=xc_pacia(address,frame),b=xc_pacibsp(address,frame);
        assert(xc_autia(a,frame)==address && xc_autibsp(b,frame)==address);
        assert(xc_pacia(address,frame)==a && xc_pacibsp(address,frame)==b);
    }
    assert(xc_autibsp(saved[0],sp)==lr && xc_pacia(lr,sp)==signed_a);
    rejects([&]{xc_retab(saved[0]^(1ULL<<48),sp);});
    using Clock=std::chrono::steady_clock;
    constexpr unsigned pairs=100000;
    auto start=Clock::now();
    for(unsigned i=0;i<pairs;i++) xc_retab(xc_pacibsp(lr+4*i,sp),sp);
    double ns=std::chrono::duration<double,std::nano>(Clock::now()-start).count()/pairs;
    std::printf("pairs=%u ns_per_pair=%.1f\n",pairs,ns);
    start=Clock::now();
    for(unsigned i=0;i<pairs;i++) xc_retab(xc_pacibsp(lr+4*(i%48),sp),sp);
    ns=std::chrono::duration<double,std::nano>(Clock::now()-start).count()/pairs;
    std::printf("reused_pairs=%u ns_per_pair=%.1f\n",pairs,ns);
}
