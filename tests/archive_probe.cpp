// SPDX-License-Identifier: GPL-3.0-or-later
// 调用真实导航层读取提示图集，覆盖索引迭代、64 位跳读和色阶模块使用的流模式。
#include "archive_input.hpp"
#include "xc2_nav_mesh.h"
#include "nxrt/log.h"
#include <chrono>
#include <cstdio>
#include <fcntl.h>
#include <unistd.h>

namespace nxrt {
void logf(LogLevel,const char*,const char*,...) {}
}

static int check(const std::string& path,FILE* out) {
    namespace fs=std::filesystem;
    if (!fs::is_directory(path) && !xc::pack::mount(path)) return 1;
    auto root=fs::path(path);
    xc::pack::ArchiveInput index(root/"bf2.arh",std::ios::binary|std::ios::ate);
    auto len=index.tellg();
    if (len<32) return 2;
    char tag[4]{};
    if (!index.seekg(0,std::ios::beg).read(tag,4) || std::string(tag,4)!="arh1") return 3;
    if (index.tellg()!=4 || !index.seekg(-4,std::ios::cur) || index.tellg()!=0) return 4;
    if (!index.seekg(-1,std::ios::end) || index.tellg()!=std::streamoff(len)-1) return 5;
    xc::pack::ArchiveInput data(root/"bf2.ard",std::ios::binary);
    if (!data.seekg(1ll<<33,std::ios::beg) || data.tellg()!=(1ll<<33)) return 6;
    if (data.seekg(-1,std::ios::beg)) return 7;
    xc2::nav::mesh_init(path);
    int rc=0;
    for (auto item:{"button","font_icon","mnu032_button_icon","mnu314_special_base01","mnu032_button_push_main"}) {
        std::vector<uint8_t> bytes;
        if (!xc2::nav::read_archive_file(std::string("/menu/image/")+item+".wilay",bytes) ||
            bytes.size()<8192) { rc=8; break; }
        uint64_t hash=14695981039346656037ull;
        for (auto v:bytes) { hash^=v; hash*=1099511628211ull; }
        std::fprintf(out,"%s %zu %016llx\n",item,bytes.size(),(unsigned long long)hash);
        std::fflush(out);
    }
    xc2::nav::mesh_shutdown();
    return rc;
}
int main(int argc,char** argv) {
#ifdef XC_PROBE_FILE
    int fd=open(XC_PROBE_FILE,O_WRONLY|O_CREAT|O_EXCL,0600);
    if (fd<0) return 9;
    FILE* out=fdopen(fd,"w");
    if (!out) { close(fd); return 10; }
    std::string path="/data/xc2-ns2-ps5/input.nup";
#else
    if (argc!=2) return 11;
    FILE* out=stdout;
    std::string path=argv[1];
#endif
    std::fprintf(out,"begin\n");
    std::fflush(out);
    auto start=std::chrono::steady_clock::now();
    int rc=check(path,out);
#ifdef XC_PROBE_FILE
    auto ms=std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-start);
    std::fprintf(out,"elapsed_ms=%lld\n",(long long)ms.count());
#else
    (void)start;
#endif
    std::fprintf(out,"result=%d\n",rc);
    std::fclose(out);
    return rc;
}
