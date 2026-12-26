// SPDX-License-Identifier: GPL-3.0-or-later
// 原包直编供引擎加载的三份文件。提交前一起核对，损坏的旧目录不覆盖、不复用。
#pragma once
#include "bindings.hpp"
#include "shader_jobs.hpp"
#include "shader_sources.hpp"
#include "package.hpp"
#include <llvm/ADT/StringRef.h>
#include <llvm/Support/SHA256.h>
#include <fcntl.h>
#include <algorithm>
namespace xc::compiler {
class ShaderArchive {
public:
    using Id=std::array<uint8_t,64>;
    using Hash=std::array<uint8_t,32>;
private:
    struct Manifest {
        uint64_t version=0x32564b5055435358ULL; // 第 2 版按原始跳转表重定位间接分支。
        Id archive{};
        Hash programs{},resources{},pack{};
        bool operator==(const Manifest&) const=default;
    };
    static_assert(sizeof(Manifest)==168);
    static bool directory(const std::string& path) {
        struct stat st{};
        return !lstat(path.c_str(),&st) && S_ISDIR(st.st_mode);
    }
    static bool digest(const std::string& name,off_t limit,Hash& out) {
        int fd=open(name.c_str(),O_RDONLY|O_NOFOLLOW|O_NONBLOCK);
        if(fd<0) return false;
        struct Close {int fd;~Close(){close(fd);}} cleanup{fd};
        struct stat st{};
        if(fstat(fd,&st) || !S_ISREG(st.st_mode) || st.st_size<=0 || st.st_size>limit) return false;
        std::vector<char> buf(256*1024);
        llvm::SHA256 hash;
        for(off_t left=st.st_size;left>0;) {
            auto n=read(fd,buf.data(),std::min<size_t>(left,buf.size()));
            if(n<0 && errno==EINTR) continue;
            if(n<=0) return false;
            hash.update(llvm::StringRef(buf.data(),size_t(n)));
            left-=n;
        }
        if(read(fd,buf.data(),1)!=0) return false;
        out=hash.final();
        return true;
    }
    static bool describe(const std::string& path,const Id& id,Manifest& out) {
        out.archive=id;
        return directory(path) && directory(path+"/spirv") &&
            shaders::existing_programs(path+"/programs.bin") &&
            digest(path+"/programs.bin",1<<20,out.programs) &&
            digest(path+"/spirv/results.tsv",32<<20,out.resources) &&
            digest(path+"/spirv.preload.pack",1<<30,out.pack);
    }
    static bool seal(const std::string& path,const Id& id) {
        Manifest value;
        if(!describe(path,id,value)) return false;
        auto* f=std::fopen((path+"/source.bin").c_str(),"wbx");
        if(!f) return false;
        const bool ok=std::fwrite(&value,sizeof value,1,f)==1 && !std::fflush(f) && !fsync(fileno(f));
        return !std::fclose(f) && ok;
    }
    struct Builder {
        Preload preload;
        ShaderJobs jobs{1};
        std::array<unsigned,6> excluded{};
        unsigned accepted=0;
        bool drain() {
            auto item=jobs.take();
            const auto* ctrl=item.control.data();
            if(!item.result.error.empty()) {
                if(item.result.error!="lowering: unsupported native opcode" &&
                   item.result.error!="lowering: native program uses lowering scratch registers") return false;
                const unsigned stage=ctrl[86]|(unsigned(ctrl[87])<<8);
                constexpr unsigned cap[]={3,4,0,0,0,15};
                return stage<excluded.size() && ++excluded[stage]<=cap[stage];
            }
            nxrt::nvn::be::ShaderInfo info;
            std::string resources;
            if(item.result.words.size()>(4u<<20) || !bind_program(item.data.data(),item.data.size(),
                ctrl,item.result,info,resources) || !preload.add(item.id,info.spirv,resources)) return false;
            ++accepted;
            return true;
        }
        static bool consume(uint64_t id,const uint8_t* src,size_t size,const uint8_t* ctrl,void* context) {
            auto& self=*static_cast<Builder*>(context);
            if(!src || !ctrl || !size || size>1048576 || (self.jobs.full() && !self.drain())) return false;
            ShaderJob job{};
            job.id=id;
            std::copy_n(ctrl,job.control.size(),job.control.begin());
            job.data.assign(src,src+size);
            self.jobs.submit(std::move(job));
            return true;
        }
    };
public:
    static bool ready(const std::string& path,const Id& id) {
        if(!directory(path)) return false;
        int fd=open((path+"/source.bin").c_str(),O_RDONLY|O_NOFOLLOW|O_NONBLOCK);
        if(fd<0) return false;
        struct stat st{};
        Manifest value,expected;
        const bool ok=!fstat(fd,&st) && S_ISREG(st.st_mode) && st.st_size==sizeof value &&
            pack::fetch(fd,0,&value,sizeof value) && value.version==expected.version && value.archive==id;
        close(fd);
        return ok && describe(path,id,expected) && value==expected;
    }
    std::string selected;
    unsigned compiled=0;
    bool reused=false;
    bool prepare(const std::string& root,std::atomic<unsigned>& progress,const std::atomic<unsigned>& stop) {
        if(!pack::active() || !directory(root) || !selected.empty() || stop) return false;
        const auto& id=pack::catalog().archive_id;
        std::string vacant;
        for(unsigned n=0;n<16;++n) {
            auto dest=root+"/shader-nup-"+std::to_string(n);
            struct stat st{};
            if(lstat(dest.c_str(),&st)) {
                if(errno==ENOENT && vacant.empty()) vacant=dest;
            } else if(ready(dest,id)) {
                selected=dest;
                progress=100;
                reused=true;
                return true;
            }
        }
        if(vacant.empty() || stop) return false;
        Builder build;
        std::vector<shaders::Program> programs;
        shaders::Stats stats;
        if(!build.preload.begin(vacant) || !shaders::scan(progress,stop,stats,programs,Builder::consume,&build)) return false;
        while(!build.jobs.empty()) if(stop || !build.drain()) return false;
        compiled=build.accepted;
        if(compiled!=12137 || build.excluded!=std::array<unsigned,6>{3,4,0,0,0,15} || stop ||
           !build.preload.finish([&](const std::string& tmp) {
               return shaders::write_programs(tmp+"/programs.bin",programs) && seal(tmp,id) && !stop;
           }) || !ready(vacant,id)) return false;
        selected=vacant;
        progress=100;
        return true;
    }
};
}
