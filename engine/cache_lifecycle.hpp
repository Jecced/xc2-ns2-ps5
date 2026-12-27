// SPDX-License-Identifier: GPL-3.0-or-later
// 只在本轮对应产物验证成功后回收旧文件。不得遍历上级目录、跟随链接或递归删除。
#pragma once
#include <algorithm>
#include <cerrno>
#include <ctime>
#include <dirent.h>
#include <fcntl.h>
#include <memory>
#include <string>
#include <string_view>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

namespace xc::cache {
class Directory {
    int fd=-1;
public:
    explicit Directory(const std::string& path):fd(open(path.c_str(),O_RDONLY|O_DIRECTORY|O_NOFOLLOW)) {}
    ~Directory() {if(fd>=0) close(fd);}
    Directory(const Directory&)=delete;
    Directory& operator=(const Directory&)=delete;
    explicit operator bool() const {return fd>=0;}
    bool exclusive() const {return fd>=0 && !flock(fd,LOCK_EX|LOCK_NB);}
    bool same(const std::string& path) const {
        struct stat before{},now{};
        Directory check(path);
        return fd>=0 && check && !fstat(fd,&before) && !fstat(check.fd,&now) &&
               before.st_dev==now.st_dev && before.st_ino==now.st_ino;
    }
};

inline bool list(const std::string& path,std::vector<std::string>& names,size_t limit=4096) {
    auto finish=[](DIR* d){closedir(d);};
    std::unique_ptr<DIR,decltype(finish)> dir(opendir(path.c_str()),finish);
    if(!dir) return false;
    for(;;) {
        errno=0;
        auto* e=readdir(dir.get());
        if(!e) return !errno;
        std::string_view name=e->d_name;
        if(name=="." || name=="..") continue;
        if(names.size()>=limit || name.empty() || name.find('/')!=name.npos) return false;
        names.emplace_back(name);
    }
}
inline bool number(std::string_view s,unsigned& out) {
    if(s.empty() || s.size()>9 || (s.size()>1 && s.front()=='0')) return false;
    unsigned n=0;
    for(char c:s) {
        if(c<'0' || c>'9') return false;
        n=n*10+unsigned(c-'0');
    }
    out=n;
    return true;
}
inline bool temporary(std::string_view& base) {
    if(base.size()<=12 || base.substr(base.size()-12,6)!=".part.") return false;
    for(char c:base.substr(base.size()-6))
        if(!((c>='0' && c<='9') || (c>='A' && c<='Z') || (c>='a' && c<='z'))) return false;
    base.remove_suffix(12);
    return true;
}
// 避开刚写入的对象、时钟异常、硬链接和非普通文件。
inline bool expired(const std::string& path,time_t now) {
    int fd=open(path.c_str(),O_RDONLY|O_NOFOLLOW|O_NONBLOCK);
    if(fd<0) return false;
    struct stat s{};
    bool ok=!fstat(fd,&s) && S_ISREG(s.st_mode) && s.st_nlink==1 &&
            s.st_mtime>0 && now>86400 && s.st_mtime<=now-86400;
    close(fd);
    return ok;
}
template<class Match>
unsigned discard_temporary(const std::string& root,Match owned) noexcept try {
    Directory lock(root);
    std::vector<std::string> names;
    if(!lock.exclusive() || !list(root,names)) return 0;
    const auto now=std::time(nullptr);
    unsigned removed=0;
    for(const auto& name:names) {
        std::string_view base=name;
        if(!temporary(base) || !owned(base)) continue;
        const auto path=root+"/"+name;
        if(expired(path,now) && lock.same(root) && !unlink(path.c_str())) ++removed;
    }
    return removed;
} catch(...) {return 0;}

struct ShaderSlots {
    static constexpr std::string_view prefix="shader-nup-";
    std::vector<unsigned> occupied;
    std::vector<std::string> partial;
    unsigned gap=0;
    bool complete=false;
    static std::string path(const std::string& root,unsigned n) {
        return root+"/shader-nup-"+std::to_string(n);
    }
    explicit ShaderSlots(const std::string& root) {
        std::vector<std::string> names;
        if(!list(root,names)) {
            // 遇到只允许按名称打开的文件系统，保留历史读取范围并禁用回收。
            for(unsigned i=0;i<16;++i) {
                struct stat st{};
                if(!lstat(path(root,i).c_str(),&st) || errno!=ENOENT) occupied.push_back(i);
            }
        } else {
            complete=true;
            for(const auto& name:names) {
                std::string_view s=name;
                if(!s.starts_with(prefix)) continue;
                s.remove_prefix(prefix.size());
                unsigned index,suffix;
                auto part=s.find(".part.");
                if(!number(s.substr(0,part),index)) continue;
                if(part==s.npos) occupied.push_back(index);
                else if(number(s.substr(part+6),suffix) && suffix<4096) partial.push_back(name);
            }
            std::sort(occupied.begin(),occupied.end());
        }
        for(unsigned n:occupied) {
            if(n!=gap) break;
            ++gap;
        }
    }
};

// 调用者先确认是同一归档的损坏目录，或本程序命名的未提交目录。
// 必须认出整个目录的结构，任何意外项目都使其原样保留。只处理两层已知文件。
inline bool discard_shader(const std::string& root,const std::string& name,bool interrupted,time_t now) {
    std::string_view suffix=name;
    if(!suffix.starts_with(ShaderSlots::prefix)) return false;
    suffix.remove_prefix(ShaderSlots::prefix.size());
    const auto at=suffix.find(".part.");
    unsigned n;
    if(!number(suffix.substr(0,at),n) || (at!=suffix.npos)!=interrupted ||
       (interrupted && (!number(suffix.substr(at+6),n) || n>=4096))) return false;
    const auto path=root+"/"+name,sub=path+"/spirv";
    Directory dir(path);
    std::vector<std::string> top,leaves,files;
    if(!dir || !list(path,top,8)) return false;
    Directory spirv(sub);
    bool has_table=false,has_source=false,has_pack=false;
    for(const auto& n:top) {
        if(n=="spirv") {
            if(!spirv || !list(sub,leaves,1)) return false;
            if(!leaves.empty()) {
                if(leaves.front()!="results.tsv") return false;
                has_table=true;
                files.push_back(sub+"/results.tsv");
            }
            continue;
        }
        if(n=="source.bin") {has_source=true;continue;}
        if(n=="spirv.preload.pack") has_pack=true;
        else if(n!="programs.bin" && n!="shader_parts.bin.xc2-v1" &&
                n!="pipeline_forecast.bin.xc2-v1" && n!="pipeline_cache.bin.xc2-v1" && n!="pipeline_keys.bin.xc2-v1") return false;
        files.push_back(path+"/"+n);
    }
    if(interrupted ? !(has_table && has_pack) : !has_source) return false;
    if(has_source) files.push_back(path+"/source.bin");
    for(const auto& f:files) if(!expired(f,now)) return false;
    if(interrupted) {
        auto begins=[](const std::string& p,std::string_view magic) {
            char bytes[16]{};
            int fd=open(p.c_str(),O_RDONLY|O_NOFOLLOW|O_NONBLOCK);
            if(fd<0) return false;
            const auto count=read(fd,bytes,sizeof bytes);
            close(fd);
            return count>=0 && std::string_view(bytes,size_t(count)).starts_with(magic);
        };
        if(!begins(sub+"/results.tsv","hash\tresources\n") ||
           !begins(path+"/spirv.preload.pack","NXSPACK1")) return false;
    }
    if(!dir.same(path) || (spirv && !spirv.same(sub))) return false;
    for(const auto& f:files) if(unlink(f.c_str())) return false;
    if(spirv && rmdir(sub.c_str())) return false;
    return !rmdir(path.c_str());
}
}
