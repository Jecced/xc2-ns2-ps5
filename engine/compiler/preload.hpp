// SPDX-License-Identifier: GPL-3.0-or-later
// 首启编译结果按条压缩。只在独立新目录中写入，完整后一次发布资源表和包。
#pragma once
#include <cstdio>
#include <cerrno>
#include <cstdint>
#include <cstring>
#include <cstdlib>
#include <span>
#include <string>
#include <unordered_set>
#include <vector>
#include <sys/stat.h>
#include <unistd.h>
#ifdef XC_PACK_TARGET
extern "C" size_t xc_encoder_ZSTD_compressBound(size_t);
extern "C" size_t xc_encoder_ZSTD_compress(void*,size_t,const void*,size_t,int);
#else
#include <zstd.h>
#endif
namespace xc::compiler {
class Preload {
    struct Header {
        char magic[8]={'N','X','S','P','A','C','K','1'};
        uint32_t version=1,count=0;
        uint64_t index=32,reserved=0;
    } header;
    struct Entry {
        char key[16];
        uint64_t hash,offset;
        uint32_t size,raw;
    };
    static_assert(sizeof(Header)==32 && sizeof(Entry)==40);
    std::string path,tmp;
    FILE *table=nullptr,*pack=nullptr;
    std::vector<Entry> entries;
    std::unordered_set<uint64_t> seen;
    std::vector<uint8_t> buffer;
    bool failed=true;
    static bool closeFile(FILE*& f) {
        if(!f) return false;
        bool ok=std::fflush(f)==0 && !std::ferror(f) && !fsync(fileno(f));
        if(std::fclose(f)) ok=false;
        f=nullptr;
        return ok;
    }
    bool vacant() const {
        struct stat st{};
        return lstat(path.c_str(),&st)<0 && errno==ENOENT;
    }
public:
    Preload()=default;
    Preload(const Preload&)=delete;
    Preload& operator=(const Preload&)=delete;
    ~Preload() {
        closeFile(table);
        closeFile(pack);
        if(!tmp.empty()) {
            unlink((tmp+"/programs.bin").c_str());
            unlink((tmp+"/source.bin").c_str());
            unlink((tmp+"/spirv/results.tsv").c_str());
            unlink((tmp+"/spirv.preload.pack").c_str());
            rmdir((tmp+"/spirv").c_str());
            rmdir(tmp.c_str());
        }
    }
    bool begin(const std::string& target) {
        if(!path.empty() || target.empty()) return false;
        path=target;
        if(!vacant()) return false;
        // PS5 的宿主未导出 mkdtemp。mkdir 原子抢占空目录，绝不复用残留内容。
        for(unsigned i=0;i<4096;++i) {
            auto name=path+".part."+std::to_string(i);
            if(!mkdir(name.c_str(),0700)) {tmp=name;break;}
            if(errno!=EEXIST) return false;
        }
        if(tmp.empty()) return false;
        if(mkdir((tmp+"/spirv").c_str(),0700)) return false;
        table=std::fopen((tmp+"/spirv/results.tsv").c_str(),"wb");
        pack=std::fopen((tmp+"/spirv.preload.pack").c_str(),"wb");
        failed=!table || !pack || std::fputs("hash\tresources\n",table)<0 ||
               std::fwrite(&header,1,sizeof header,pack)!=sizeof header;
        return !failed;
    }
    bool add(uint64_t id,std::span<const uint32_t> words,const std::string& resources) {
        if(failed) return false;
        failed=true;
        if(words.size()<5 || words.size()>(16u<<20) || words[0]!=0x07230203 ||
           resources.find_first_of("\t\r\n\0",0,4)!=std::string::npos ||
           entries.size()>=12137 || !seen.insert(id).second) return false;
        char key[17];
        std::snprintf(key,sizeof key,"%016llx",(unsigned long long)id);
        auto row=key+std::string("\t")+resources;
        Entry e{};
        std::memcpy(e.key,key,16);
        e.hash=0xcbf29ce484222325ULL;
        for(unsigned char c:row) e.hash=(e.hash^c)*0x100000001b3ULL;
        e.offset=header.index;
        e.raw=uint32_t(words.size_bytes());
#ifdef XC_PACK_TARGET
        buffer.resize(xc_encoder_ZSTD_compressBound(e.raw));
        auto n=xc_encoder_ZSTD_compress(buffer.data(),buffer.size(),words.data(),e.raw,3);
#else
        buffer.resize(ZSTD_compressBound(e.raw));
        auto n=ZSTD_compress(buffer.data(),buffer.size(),words.data(),e.raw,3);
#endif
        if(!n || n>buffer.size() || std::fwrite(buffer.data(),1,n,pack)!=n ||
           std::fwrite(row.data(),1,row.size(),table)!=row.size() || std::fputc('\n',table)==EOF) return false;
        e.size=uint32_t(n);
        entries.push_back(e);
        header.index+=n;
        failed=false;
        return true;
    }
    bool finish() {return finish([](const std::string&){return true;});}
    template<class Seal>
    bool finish(Seal seal) {
        if(failed || entries.size()!=12137) return false;
        failed=true;
        header.count=uint32_t(entries.size());
        if(std::fwrite(entries.data(),sizeof(Entry),entries.size(),pack)!=entries.size() ||
           std::fseek(pack,0,SEEK_SET) || std::fwrite(&header,1,sizeof header,pack)!=sizeof header ||
           !closeFile(pack) || !closeFile(table) || !seal(tmp) || !vacant() ||
           std::rename(tmp.c_str(),path.c_str())) return false;
        tmp.clear();
        return true;
    }
};
}
