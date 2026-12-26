// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cerrno>
#include <cstdlib>
#include <cstdio>
#include <fcntl.h>
#include <string>
#include <sys/stat.h>
#include <unistd.h>

namespace xc::host {
// 安装模板只在可写目录没有配置时导入一次。缺模板、读取中断或写满时沿用内置默认值。
inline bool seed_config(const char* source,const char* dest) {
    struct stat s{};
    if(!lstat(dest,&s) || errno!=ENOENT) return false;
    int input=open(source,O_RDONLY|O_NOFOLLOW|O_NONBLOCK);
    if(input<0) return false;
    struct Close {int fd;~Close(){close(fd);}} finish{input};
    if(fstat(input,&s) || !S_ISREG(s.st_mode) || s.st_size<=0 || s.st_size>65536) return false;
    std::string tmp=std::string(dest)+".part.XXXXXX";
    int output=mkstemp(tmp.data());
    if(output<0) return false;
    char buffer[4096];
    off_t total=0;
    while(total<s.st_size) {
        ssize_t n=read(input,buffer,sizeof buffer);
        if(n<0 && errno==EINTR) continue;
        if(n<=0 || n>s.st_size-total) break;
        ssize_t sent=0;
        while(sent<n) {
            ssize_t count=write(output,buffer+sent,size_t(n-sent));
            if(count<0 && errno==EINTR) continue;
            if(count<=0) break;
            sent+=count;
        }
        if(sent!=n) break;
        total+=n;
    }
    const bool ok=total==s.st_size && read(input,buffer,1)==0 && !fsync(output);
    if(!close(output) && ok && lstat(dest,&s)<0 && errno==ENOENT && !std::rename(tmp.c_str(),dest))
        return true;
    unlink(tmp.c_str());
    return false;
}
}
