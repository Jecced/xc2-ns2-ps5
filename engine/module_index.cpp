// SPDX-License-Identifier: GPL-3.0-or-later
// 与真机复用相同的目录校验。仅向本地构建进程提供指定的模块位置。
#include "pack.hpp"
#include <cstdio>
#include <fcntl.h>
#include <unistd.h>
int main(int argc,char** argv) {
    if (argc!=2) return 1;
    int fd=open(argv[1],O_RDONLY);
    xc::pack::Index index;
    if (fd<0 || !xc::pack::parse(fd,index)) return 2;
    close(fd);
    for (auto name:{"rtld","main","main.npdm","subsdk0","subsdk1","subsdk2","subsdk3","sdk"}) {
        auto i=index.modules.find(name);
        if (i==index.modules.end() || !i->second.size || i->second.size>128u<<20 ||
            i->second.stored>128u<<20) return 3;
        auto& e=i->second;
        std::printf("%s %llu %llu %llu %u\n",name,(unsigned long long)e.offset,
                    (unsigned long long)e.stored,(unsigned long long)e.size,e.codec);
    }
}
