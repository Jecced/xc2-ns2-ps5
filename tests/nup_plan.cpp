// SPDX-License-Identifier: GPL-3.0-or-later
// 参数为测试专用路径，允许指向只读原包的链接，索引记录在链接旁边。
#include "package.hpp"
#include <cassert>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <thread>
int main(int argc,char** argv) {
    using namespace xc::pack;
    assert(argc==4 && mount(argv[1]));
    IndexPlan plan;
    std::printf("pending=%zu reuse=%u bytes=%llu\n",plan.jobs.size(),plan.reused,
                (unsigned long long)plan.total);
    std::fflush(stdout);
    assert(plan.jobs.size()==std::strtoul(argv[2],nullptr,10));
    if (plan.jobs.empty()) return 0;
    unsigned cancel=std::strtoul(argv[3],nullptr,10);
    auto start=std::chrono::steady_clock::now();
    std::thread worker([&]{plan.run();});
    uint64_t last=0;
    while (!plan.finished) {
        auto n=plan.scanned();
        assert(n>=last && n<=plan.total);
        last=n;
        if (cancel && plan.current>=cancel) plan.stop=1;
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    worker.join();
    assert(plan.ok==!cancel);
    if (!cancel) assert(plan.scanned()==plan.total && IndexPlan{}.jobs.empty());
    std::printf("completed=%d time=%.3f\n",plan.ok,
        std::chrono::duration<double>(std::chrono::steady_clock::now()-start).count());
}
