// SPDX-License-Identifier: GPL-3.0-or-later
// 仅保存分片边界和少数缺项。不从清单取得可执行指针，所有函数仍须重新从映像转换。
#pragma once
#include "nx_partition.hpp"
#include <cstring>
#include <cstdio>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
namespace xc::compiler {
class LayoutCache {
    using Id=std::array<uint8_t,64>;
    using Hash=std::array<uint8_t,32>;
    struct Header {
        uint64_t version=0x3150414d324358ULL;
        Id archive{};
        uint32_t ends=0,missing=0;
    };
    static_assert(sizeof(Header)==80);
    static bool valid(const std::vector<uint64_t>& rows) {
        return std::is_sorted(rows.begin(),rows.end()) &&
            std::adjacent_find(rows.begin(),rows.end())==rows.end() &&
            std::all_of(rows.begin(),rows.end(),[](uint64_t a){return a && !(a&3);});
    }
public:
    static bool load(const std::string& path,const Id& id,ShardLayout& map) {
        map={};
        const int fd=open(path.c_str(),O_RDONLY|O_NOFOLLOW|O_NONBLOCK);
        if(fd<0) return false;
        struct Close {int fd;~Close(){close(fd);}} cleanup{fd};
        struct stat st{};
        if(fstat(fd,&st) || !S_ISREG(st.st_mode) || st.st_size<120 || st.st_size>65536) return false;
        std::vector<uint8_t> data(st.st_size);
        for(size_t done=0;done<data.size();) {
            auto n=read(fd,data.data()+done,data.size()-done);
            if(n<0 && errno==EINTR) continue;
            if(n<=0) return false;
            done+=n;
        }
        Header h;
        Hash expected;
        std::memcpy(&h,data.data(),sizeof h);
        std::memcpy(&expected,data.data()+data.size()-sizeof expected,sizeof expected);
        if(h.version!=Header{}.version || h.archive!=id || !h.ends || h.ends>2048 || h.missing>4096 ||
           sizeof h+8*(h.ends+h.missing)+sizeof expected!=data.size() ||
           source_digest(std::span(data).first(data.size()-sizeof expected))!=expected) return false;
        ShardLayout temp;
        temp.ends.resize(h.ends);
        temp.missing.resize(h.missing);
        std::memcpy(temp.ends.data(),data.data()+sizeof h,h.ends*8);
        if(h.missing) std::memcpy(temp.missing.data(),data.data()+sizeof h+h.ends*8,h.missing*8);
        if(!valid(temp.ends) || !valid(temp.missing)) return false;
        map=std::move(temp);
        return true;
    }
    static bool save(const std::string& path,const Id& id,ShardLayout map) {
        if(map.ends.empty() || map.ends.size()>2048 || map.missing.size()>4096) return false;
        std::sort(map.ends.begin(),map.ends.end());
        std::sort(map.missing.begin(),map.missing.end());
        if(!valid(map.ends) || !valid(map.missing)) return false;
        Header h;
        h.archive=id;
        h.ends=uint32_t(map.ends.size());
        h.missing=uint32_t(map.missing.size());
        std::vector<uint8_t> data(sizeof h+8*(h.ends+h.missing));
        std::memcpy(data.data(),&h,sizeof h);
        std::memcpy(data.data()+sizeof h,map.ends.data(),8*h.ends);
        if(h.missing) std::memcpy(data.data()+sizeof h+8*h.ends,map.missing.data(),8*h.missing);
        const auto hash=source_digest(data);
        auto tmp=path+".part.XXXXXX";
        const int fd=mkstemp(tmp.data());
        if(fd<0) return false;
        FILE* file=fdopen(fd,"wb");
        if(!file) {close(fd);unlink(tmp.c_str());return false;}
        bool ok=std::fwrite(data.data(),1,data.size(),file)==data.size() &&
            std::fwrite(hash.data(),1,hash.size(),file)==hash.size() && !std::fflush(file) && !fsync(fd);
        if(std::fclose(file) || !ok || std::rename(tmp.c_str(),path.c_str())) {
            unlink(tmp.c_str());
            return false;
        }
        return true;
    }
};
}
