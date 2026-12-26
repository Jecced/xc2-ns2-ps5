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
extern "C" uint64_t xc_pacibsp(uint64_t,uint64_t);
extern "C" uint64_t xc_autibsp(uint64_t,uint64_t);
extern "C" void xc_retab(uint64_t,uint64_t);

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
    // 用两个独立的栈帧检查错用 SP 的情况，避免单个截断认证码偶然相同。
    for(unsigned i=0;i<2;i++) {
        const auto frame=sp-32*i;
        if(xc_pacibsp(lr,frame)!=xc_pacibsp(lr,frame-16)) {
            rejects([&]{xc_autibsp(xc_pacibsp(lr,frame),frame-16);});
            break;
        }
        assert(i==0);
    }
    using Clock=std::chrono::steady_clock;
    constexpr unsigned pairs=100000;
    auto start=Clock::now();
    for(unsigned i=0;i<pairs;i++) xc_retab(xc_pacibsp(lr+4*i,sp),sp);
    double ns=std::chrono::duration<double,std::nano>(Clock::now()-start).count()/pairs;
    std::printf("pairs=%u ns_per_pair=%.1f\n",pairs,ns);
}
