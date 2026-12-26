// SPDX-License-Identifier: GPL-3.0-or-later
// 独立验证制品，不能被运行时的着色器加载器识别。编译后逐个写入，不保留全部程序。
#pragma once
#include "compiler/shader_jobs.hpp"
#include <memory>
#ifdef XC_PACK_TARGET
#include "compiler/bindings.hpp"
#endif
#include <llvm/Support/SHA256.h>
#include <llvm/ADT/StringRef.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <cstdio>
#include <array>
#include <algorithm>
namespace xc::compiler {
class ShaderTrial {
    using Id=std::array<uint8_t,64>;
    using Digest=std::array<uint8_t,32>;
    static constexpr uint64_t version=0x32564b4358545354ull;
    struct Header {
        uint64_t tag;
        Id archive;
        Digest sha;
    };
    struct Record {uint64_t id;uint32_t count,stage;};
    static_assert(sizeof(Record)==16 && sizeof(Header)==104);
    std::string path,temp;
    FILE* file=nullptr;
    llvm::SHA256 sha;
    Header header;
    std::unique_ptr<ShaderJobs> jobs;
    std::array<unsigned,6> excluded{};
    bool failed=false;
#ifdef XC_PACK_TARGET
    Preload preload;
#endif
    // 每条记录单独计算摘要，再按写入顺序核对整个清单。
    static void append(llvm::SHA256& hash,llvm::SHA256& record) {
        const auto part=record.final();
        hash.update(llvm::StringRef(reinterpret_cast<const char*>(part.data()),part.size()));
    }
    bool put(const Record& r,const uint32_t* data) {
        llvm::SHA256 record;
        record.update(llvm::StringRef(reinterpret_cast<const char*>(&r),sizeof r));
        record.update(llvm::StringRef(reinterpret_cast<const char*>(data),4*r.count));
        append(sha,record);
        return std::fwrite(&r,1,sizeof r,file)==sizeof r && std::fwrite(data,4,r.count,file)==r.count;
    }
    bool check(FILE* f) {
        Header read{};
        if(std::fread(&read,1,sizeof read,f)!=sizeof read || read.tag!=version ||
           read.archive!=header.archive) return false;
        llvm::SHA256 hash;
        for(unsigned i=0;i<12137;++i) {
            Record r{};
            if(std::fread(&r,1,sizeof r,f)!=sizeof r || r.count<5 || r.count>(4u<<20) ||
               (r.stage>2 && r.stage!=5)) return false;
            llvm::SHA256 record;
            record.update(llvm::StringRef(reinterpret_cast<const char*>(&r),sizeof r));
            uint32_t buf[4096];
            for(uint32_t pos=0;pos<r.count;) {
                unsigned n=std::min(4096u,r.count-pos);
                if(std::fread(buf,4,n,f)!=n || (!pos && buf[0]!=0x07230203)) return false;
                record.update(llvm::StringRef(reinterpret_cast<const char*>(buf),4*n));
                pos+=n;
            }
            append(hash,record);
        }
        return std::fgetc(f)==EOF && !std::ferror(f) && hash.final()==read.sha;
    }
public:
    unsigned compiled=0,rejected=0;
    ShaderTrial(std::string root,const Id& id):path(root+"/vk191.trial"),header{version,id,{}} {}
    ShaderTrial(const ShaderTrial&)=delete;
    ShaderTrial& operator=(const ShaderTrial&)=delete;
    ~ShaderTrial() {
        if(file) std::fclose(file);
        if(!temp.empty()) unlink(temp.c_str());
    }
    bool ready() {
        int fd=open(path.c_str(),O_RDONLY|O_NOFOLLOW|O_NONBLOCK);
        if(fd<0) return false;
        struct stat st{};
        if(fstat(fd,&st) || !S_ISREG(st.st_mode) || st.st_size>(2ll<<30)) {close(fd);return false;}
        FILE* f=fdopen(fd,"rb");
        if(!f) {close(fd);return false;}
        bool ok=check(f);
        std::fclose(f);
        return ok;
    }
    bool begin() {
        if(file || jobs || failed) return false;
        jobs=std::make_unique<ShaderJobs>(3);
#ifdef XC_PACK_TARGET
        if(!preload.begin(path+".cache")) return false;
#endif
        std::string name=path+".part.XXXXXX";
        int fd=mkstemp(name.data());
        if(fd<0) return false;
        temp=name;
        file=fdopen(fd,"wb");
        if(!file) {close(fd);return false;}
        return std::fwrite(&header,1,sizeof header,file)==sizeof header;
    }
    static bool consume(uint64_t id,const uint8_t* src,size_t size,const uint8_t* ctrl,void* context) {
        if(!context) return false;
        auto& self=*static_cast<ShaderTrial*>(context);
        if(self.failed || !self.file || !self.jobs) return false;
        try {
            if(src && ctrl && size && size<=1048576 && (!self.jobs->full() || self.write_next())) {
                ShaderJob job{};
                job.id=id;
                std::copy_n(ctrl,job.control.size(),job.control.begin());
                job.data.assign(src,src+size);
                self.jobs->submit(std::move(job));
                return true;
            }
        } catch(const std::exception&) {}
        self.failed=true;
        return false;
    }
private:
    bool write_next() {
        auto [id,ctrl,code,stage,vk]=jobs->take();
        if(!vk.error.empty()) {
            if(vk.error!="lowering: unsupported native opcode" &&
               vk.error!="lowering: native program uses lowering scratch registers") return false;
            const unsigned type=ctrl[86]|(unsigned(ctrl[87])<<8);
            constexpr unsigned limit[]={3,4,0,0,0,15};
            if(type>=excluded.size() || ++excluded[type]>limit[type]) return false;
            return ++rejected<=22;
        }
        if(vk.words.empty() || vk.words.size()>(4u<<20) || compiled>=12137) return false;
        Record r{id,uint32_t(vk.words.size()),stage};
        if(!put(r,vk.words.data())) return false;
#ifdef XC_PACK_TARGET
        nxrt::nvn::be::ShaderInfo info;
        std::string resources;
        if(!bind_program(code.data(),code.size(),ctrl.data(),vk,info,resources) ||
           !preload.add(id,info.spirv,resources)) return false;
#endif
        if(++compiled%1000==0) std::fprintf(stderr,"shader-trial compiled=%u\n",compiled);
        return true;
    }
public:
    bool finish() {
        if(failed || !jobs) return false;
        try {
            while(!jobs->empty()) if(!write_next()) {failed=true;return false;}
        } catch(const std::exception&) {failed=true;return false;}
        if(!file || compiled!=12137 || rejected!=22) return false;
        jobs.reset();
        header.sha=sha.final();
        if(std::fseek(file,0,SEEK_SET) || std::fwrite(&header,1,sizeof header,file)!=sizeof header ||
           std::fflush(file) || fsync(fileno(file))) return false;
        int rc=std::fclose(file);
        file=nullptr;
        if(rc) return false;
#ifdef XC_PACK_TARGET
        if(!preload.finish()) return false;
#endif
        if(std::rename(temp.c_str(),path.c_str())) return false;
        temp.clear();
        return ready();
    }
};
}
