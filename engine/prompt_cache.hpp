// SPDX-License-Identifier: GPL-3.0-or-later
// 仅缓存按键纹理特征。匹配长度、数量和位置由程序控制，不从缓存文件读取。
#pragma once
#include "pack.hpp"
#include "common/xxhash.h"
#include <algorithm>
#include <cerrno>
#include <cstddef>
#include <cstdio>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace xc::prompt {
struct Signature {
    uint64_t head,full;
    bool matches(const void* bytes,size_t n) const {
        return n>=64 && XXH64(bytes,64,1)==head && XXH64(bytes,n,2)==full;
    }
};
inline Signature identify(const void* bytes,size_t n) {
    return {XXH64(bytes,std::min<size_t>(64,n),1),XXH64(bytes,n,2)};
}
using Id=std::array<uint8_t,64>;
using Features=std::array<Signature,12>;
constexpr size_t lengths[]={4096,4096,16384,4096};
constexpr size_t push_length=16384;
constexpr uint64_t version=0x3153474953324358ull;
struct Record {
    uint64_t schema;
    Id id;
    Features features;
    uint64_t check;
    uint64_t checksum() const { return XXH64(this,offsetof(Record,check),0); }
};
static_assert(sizeof(Record)==272);
inline bool known(const Id& id) {
    auto nz=[](uint8_t b){return b!=0;};
    return std::any_of(id.begin(),id.begin()+32,nz) && std::any_of(id.begin()+32,id.end(),nz);
}
inline bool load(const std::string& path,const Id& id,Features& features) {
    if (!known(id)) return false;
    int fd=open(path.c_str(),O_RDONLY|O_NOFOLLOW|O_NONBLOCK);
    if (fd<0) return false;
    struct stat st{};
    Record r{};
    bool ok=!fstat(fd,&st) && S_ISREG(st.st_mode) && st.st_size==sizeof r && pack::fetch(fd,0,&r,sizeof r);
    close(fd);
    if (!ok || r.schema!=version || r.id!=id || r.check!=r.checksum()) return false;
    features=r.features;
    return true;
}
inline bool save(const std::string& path,const Id& id,const Features& features) {
    if (!known(id)) return false;
    Record r{version,id,features,0};
    r.check=r.checksum();
    const auto tmp=path+".tmp-"+std::to_string(getpid());
    int fd=open(tmp.c_str(),O_WRONLY|O_CREAT|O_EXCL,0600);
    if (fd<0) return false;
    size_t done=0;
    while (done<sizeof r) {
        auto n=write(fd,reinterpret_cast<const uint8_t*>(&r)+done,sizeof r-done);
        if (n<0 && errno==EINTR) continue;
        if (n<=0) break;
        done+=n;
    }
    if (!close(fd) && done==sizeof r && !std::rename(tmp.c_str(),path.c_str())) return true;
    unlink(tmp.c_str());
    return false;
}
}
