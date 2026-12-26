// SPDX-License-Identifier: GPL-3.0-or-later
// 只测编译，禁止执行未完成的模块。只传入 NUP 和私有缓存目录。
#include "nx_archive.hpp"
#include <chrono>
#include <cstdio>
extern "C" const char _binary_headers_cpp_start[],_binary_headers_cpp_end[];
namespace xc::pack { bool mount_trial(const std::string&,const std::string&); }
int main(int argc,char** argv) try {
    using namespace xc::compiler;
    using Clock=std::chrono::steady_clock;
    auto start=Clock::now();
    if((argc!=3 && argc!=4) || !xc::pack::mount_trial(argv[1],argv[2])) return 2;
    const auto len=uintptr_t(_binary_headers_cpp_end)-uintptr_t(_binary_headers_cpp_start);
    if(!len || len>(8u<<20)) return 3;
    const auto workers=argc==4?std::stoul(argv[3]):3;
    if(!workers || workers>maxNativeWorkers) return 3;
    const auto stats=compile_archive(argv[2],std::string(_binary_headers_cpp_start,len),workers);
    const double seconds=std::chrono::duration<double>(Clock::now()-start).count();
    std::printf("functions=%zu/%zu instructions=%zu units=%zu hits=%zu bytes=%zu tables=%zu reused=%zu tableBytes=%zu total=%.3f complete=%d\n",
                stats.converted,stats.entries,stats.operations,stats.units,stats.hits,stats.bytes,stats.tables,
                stats.reusedTables,stats.tableBytes,seconds,stats.complete());
    return stats.complete()?0:4;
} catch(const std::exception& e) {
    std::fprintf(stderr,"%s\n",e.what());
    return 5;
}
