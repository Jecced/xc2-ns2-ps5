// SPDX-License-Identifier: GPL-3.0-or-later
#include <xc/runtime.hpp>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#include <string>

namespace xc {
namespace {
// 目标平台与离线测试平台均使用小端。固定格式只用于本项目私有缓存。
struct Header {
    uint32_t magic, version;
    CacheId id;
    uint64_t length;
    uint32_t crc, reserved;
};
static_assert(sizeof(Header)==cache_header_size);
uint32_t checksum(std::span<const uint8_t> data) {
    static constexpr auto table=[] {
        std::array<uint32_t,256> t{};
        for (unsigned i=0;i<256;++i) {
            uint32_t c=i;
            for (int j=0;j<8;++j) c=(c>>1)^((c&1)?0xedb88320u:0);
            t[i]=c;
        }
        return t;
    }();
    uint32_t c=~0u;
    for (auto v:data) c=(c>>8)^table[(c^v)&255];
    return ~c;
}

bool write_all(int fd,const void* ptr,size_t n) {
    auto p=static_cast<const uint8_t*>(ptr);
    while (n) {
        auto count=::write(fd,p,n);
        if (count<0 && errno==EINTR) continue;
        if (count<=0) return false;
        n-=count;
        p+=count;
    }
    return true;
}

WriteResult store(const char* path,const Header* header,std::span<const uint8_t> data) {
    if (!path || !*path || data.empty()) return WriteResult::failed;
    const std::string file(path);
    std::string tmp=file+".writing";
    auto slash=file.rfind('/');
    const std::string dir=slash==std::string::npos ? "." : file.substr(0,slash ? slash : 1);
    // 缓存上层已串行化保存，使用独立临时名，遗留半成品不再阻断之后的完整快照。
    // 普通替换仍沿用独占约定，不覆盖其他写入方。
    int fd;
    if (header) {
        tmp+=".XXXXXX";
        fd=::mkstemp(tmp.data());
    } else fd=::open(tmp.c_str(),O_WRONLY|O_CREAT|O_EXCL,0600);
    if (fd<0) return WriteResult::failed;
    bool ok=(!header || write_all(fd,header,sizeof *header)) &&
        write_all(fd,data.data(),data.size()) && ::fsync(fd)==0;
    int closed=::close(fd);
    if (!ok || closed || ::rename(tmp.c_str(),path)) {
        ::unlink(tmp.c_str());
        return WriteResult::failed;
    }
    int parent=::open(dir.c_str(),O_RDONLY|O_DIRECTORY);
    if (parent<0) return WriteResult::replaced;
    bool synced=::fsync(parent)==0;
    ::close(parent);
    return synced ? WriteResult::durable : WriteResult::replaced;
}
}

WriteResult replace_file(const char* path,std::span<const uint8_t> data) {
    return store(path,nullptr,data);
}
WriteResult save_cache(const char* path,CacheId id,std::span<const uint8_t> bytes) {
    Header h{0x31434358,1,id,bytes.size(),checksum(bytes),0};
    return store(path,&h,bytes);
}
bool load_cache(const char* path,CacheId id,std::span<uint8_t> dst) {
    if (!path || dst.empty()) return false;
    auto f=std::fopen(path,"rb");
    if (!f) return false;
    Header h{};
    bool ok=std::fread(&h,sizeof h,1,f)==1 && h.magic==0x31434358 && h.version==1 &&
        !h.reserved && h.id.abi==id.abi && h.id.inputs==id.inputs && h.id.options==id.options &&
        h.length==dst.size() && std::fread(dst.data(),1,dst.size(),f)==dst.size() &&
        std::fgetc(f)==EOF && !std::ferror(f) && checksum(dst)==h.crc;
    std::fclose(f);
    return ok;
}
} // namespace xc
