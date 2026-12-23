// SPDX-License-Identifier: GPL-3.0-or-later
// 在 PS5 上验证游戏实际使用的 RomFS 布局、跨层路径和数据区读取。
#include "package.hpp"
#include "services/fs_romfs.h"
#include "nxrt/write_watch.h"
#include "nxrt/log.h"
#include <algorithm>
#include <cstdio>
#include <fcntl.h>
#include <unistd.h>
#include <vector>

using namespace xc::pack;
// 自测仅写进程私有缓冲区，不创建来宾地址空间、图形设备或标题日志。
namespace nxrt {
void diag_note_file(const char*,const char*) {}
bool log_enabled(LogLevel) { return false; }
void logf(LogLevel,const char*,const char*,...) {}
namespace mem::ww {
OsWriteScope::OsWriteScope(const void*,uint64_t) {}
OsWriteScope::~OsWriteScope()=default;
}
}
using nxrt::services::fs::RomfsImage;
static int check(FILE* out) {
    if (!mount("/data/xc2-ns2-ps5/input.nup")) return 1;
    RomfsImage img;
    std::string err;
    if (img.build(addon(0x0100e95004039062ull),&err)) return 2;
    for (auto& [id,tree]:catalog().images) {
        err.clear();
        if (!img.build(id?addon(id):source(),&err)) {
            std::fprintf(out,"build failed %s\n",err.c_str());
            return 3;
        }
        auto stats=img.stats();
        if (stats.files!=tree.size()) return 4;
        std::vector<uint8_t> a,b;
        size_t probes=0;
        for (auto& [name,e]:tree) {
            uint64_t offset=0,len=0;
            if (!img.file_extent("/"+name,&offset,&len) || len!=e.size) return 5;
            if (probes>=2 || !len) continue;
            a.resize(std::min<uint64_t>(len,65537)); b.resize(a.size());
            if (!img.read(offset,a.data(),a.size()) || !read(tree,name,0,b.data(),b.size()) || a!=b)
                return 6;
            ++probes;
        }
        std::fprintf(out,"image %016llx files=%u dirs=%u samples=%zu\n",
                     (unsigned long long)id,stats.files,stats.dirs,probes);
        std::fflush(out);
    }
    return 0;
}
int main() {
    int fd=open(XC_PROBE_FILE,O_WRONLY|O_CREAT|O_EXCL,0600);
    if (fd<0) return 7;
    FILE* out=fdopen(fd,"w");
    if (!out) { close(fd); return 8; }
    std::fprintf(out,"begin\n");
    std::fflush(out);
    int rc=check(out);
    std::fprintf(out,"result=%d\n",rc);
    std::fclose(out);
    return rc;
}
