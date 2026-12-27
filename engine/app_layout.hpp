// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "config_seed.hpp"
#include "paths.hpp"
#include "storage.hpp"
#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>

namespace xc::storage {
namespace detail {
enum class Kind { missing, file, dir, unsafe };
inline Kind kind(const std::string& path) {
    struct stat s{};
    if(lstat(path.c_str(),&s)) return errno==ENOENT?Kind::missing:Kind::unsafe;
    if(S_ISDIR(s.st_mode)) return Kind::dir;
    return S_ISREG(s.st_mode)?Kind::file:Kind::unsafe;
}
inline bool ensure(const std::string& path) {
    return (!mkdir(path.c_str(),0700) || errno==EEXIST) && kind(path)==Kind::dir;
}
template<class Visit>
bool each(const std::string& path,Visit visit) {
    std::unique_ptr<DIR,int(*)(DIR*)> dir(opendir(path.c_str()),closedir);
    if(!dir) return false;
    for(;;) {
        errno=0;
        auto d=readdir(dir.get());
        if(!d) return !errno;
        std::string name=d->d_name;
        if(name!="." && name!=".." && !visit(name)) return false;
    }
}
struct Fd {
    int value;
    ~Fd(){ if(value>=0) close(value); }
};
// 失败时仅撤销本次独占创建的暂存文件。断电留下的目录和旧数据均不参与清理。
struct Staging {
    std::vector<std::string> files,dirs;
    bool published=false;
    ~Staging() {
        if(published) return;
        for(const auto& file:files) unlink(file.c_str());
        for(auto it=dirs.rbegin();it!=dirs.rend();++it) rmdir(it->c_str());
    }
};
// 仅小型玩家数据使用复制。同步后重新打开，两端逐字节比对，原件保留。
inline bool clone_file(const std::string& src,const std::string& dst,Staging& tx) {
    Fd in{open(src.c_str(),O_RDONLY|O_NOFOLLOW)};
    struct stat before{};
    if(in.value<0 || fstat(in.value,&before) || !S_ISREG(before.st_mode)) return false;
    Fd out{open(dst.c_str(),O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW,0600)};
    if(out.value<0) return false;
    tx.files.push_back(dst);
    std::vector<char> buf(32768),check(buf.size());
    for(off_t pos=0;pos<before.st_size;) {
        const auto n=pread(in.value,buf.data(),buf.size(),pos);
        if(n<=0) return false;
        for(ssize_t i=0;i<n;) {
            const auto sent=write(out.value,buf.data()+i,n-i);
            if(sent<=0) return false;
            i+=sent;
        }
        pos+=n;
    }
    if(fsync(out.value)) return false;
    int rc=close(out.value);
    out.value=-1;
    if(rc) return false;
    Fd copy{open(dst.c_str(),O_RDONLY|O_NOFOLLOW)};
    struct stat disk{},after{};
    if(copy.value<0 || fstat(copy.value,&disk) || disk.st_size!=before.st_size) return false;
    for(off_t pos=0;pos<before.st_size;) {
        const auto n=pread(in.value,buf.data(),buf.size(),pos);
        if(n<=0 || pread(copy.value,check.data(),n,pos)!=n || std::memcmp(buf.data(),check.data(),n)) return false;
        pos+=n;
    }
    return !fstat(in.value,&after) && before.st_size==after.st_size && before.st_mtime==after.st_mtime;
}
inline bool clone_tree(const std::string& src,const std::string& dst,Staging& tx,unsigned depth=0) {
    if(depth>32 || kind(src)!=Kind::dir || mkdir(dst.c_str(),0700)) return false;
    tx.dirs.push_back(dst);
    return each(src,[&](const std::string& name){
        auto from=src+"/"+name, to=dst+"/"+name;
        const auto k=kind(from);
        if(k==Kind::dir) return clone_tree(from,to,tx,depth+1);
        return k==Kind::file && clone_file(from,to,tx);
    });
}
inline bool sidecar(const std::string& name) {
    constexpr std::string_view prefix="input.nup.blocks-v1-";
    if(name.starts_with(prefix))
        return name.size()>prefix.size() && name.find_first_not_of("0123456789",prefix.size())==std::string::npos;
    return name=="input.nup.pages-v1.cache" || name=="input.nup.boot-v1.cache" ||
           name=="input.nup.prompts-v1.cache" || name=="input.nup.audio-v2.cache";
}
inline bool move_new(const std::string& from,const std::string& to,Kind want) {
    auto src=kind(from),dst=kind(to);
    if(src==Kind::missing) return true;
    if(src!=want) return false;
    if(dst==want) return true; // 新版原件优先，旧副本留在原处。
    return dst==Kind::missing && !std::rename(from.c_str(),to.c_str());
}
inline bool mark(const std::string& stage,bool imported,Staging& tx) {
    int fd=open((stage+"/layout-v1").c_str(),O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW,0600);
    if(fd<0) return false;
    tx.files.push_back(stage+"/layout-v1");
    const bool ok=write(fd,imported?"migrate\n":"install\n",8)==8 && !fsync(fd);
    return !close(fd) && ok;
}
}

// 仅在本机正式目录应用启用。保留静态诊断程序和已有外置盘的工作目录。
inline const char* choose_root(const char* previous) {
    if(detail::kind(app)==detail::Kind::missing) return previous;
    if(detail::kind(std::string(app)+"/user")!=detail::Kind::missing ||
       !host::find_nup(app,false).empty() || !std::strcmp(previous,legacy)) return app;
    return previous;
}

inline bool prepare(const std::string& root,const std::string& old,const char* defaults) {
    using namespace detail;
    if(kind(root)!=Kind::dir || !ensure(root+"/cache")) return false;
    const auto user=root+"/user";
    if(kind(user)==Kind::dir && origin(root)!=Origin::invalid) {
        struct stat st{};
        return !lstat((user+"/xc2ns2.ini").c_str(),&st) && S_ISREG(st.st_mode) && st.st_size>0;
    }
    if(kind(user)!=Kind::missing && (kind(user)!=Kind::dir ||
        !each(user,[](const std::string&){return false;}))) return false;
    const auto old_kind=kind(old);
    if(old_kind!=Kind::missing && old_kind!=Kind::dir) return false;
    const bool present=old_kind==Kind::dir;
    const auto local=host::find_nup(root,true);
    const auto original=local.empty() && present ? host::find_nup(old,true):std::string{};
    if(local.empty() && original.empty()) return false;
    const auto target=original.empty()?std::string{}:root+"/"+original.substr(original.rfind('/')+1);
    if(!original.empty() && kind(target)!=Kind::missing) return false;

    // 仅确认完整目录的原包才允许迁移。每次启动只读包头，完整解析仅发生在首次导入。
    {
        const auto& file=local.empty()?original:local;
        Fd in{open(file.c_str(),O_RDONLY|O_NOFOLLOW)};
        pack::Index index;
        if(in.value<0 || !pack::parse(in.value,index)) return false;
    }
    // 所有账号、游戏选项、事务日志和待恢复请求随存档树一同发布。
    // 任何中断只留下未启用的暂存目录，绝不把空档当作迁移成功。
    std::string stage;
    for(unsigned attempt=0;;++attempt) {
        stage=root+"/.user-import-"+std::to_string(getpid())+"-"+std::to_string(attempt);
        if(!mkdir(stage.c_str(),0700)) break;
        if(errno!=EEXIST || attempt>=99) return false;
    }
    Staging tx;
    tx.dirs.push_back(stage);
    const auto ini=stage+"/xc2ns2.ini";
    auto previous=old+"/xc2ns2.ini";
    const auto prior=kind(previous);
    if(prior==Kind::file) {
        struct stat st{};
        if(lstat(previous.c_str(),&st) || st.st_size<=0 || !clone_file(previous,ini,tx)) return false;
    } else {
        if(prior!=Kind::missing || !host::seed_config(defaults,ini.c_str())) return false;
        tx.files.push_back(ini);
    }
    if(present) {
        for(auto base:{"save","save-301","save-game"}) for(auto suffix:{"",".xc2-history"}) {
            auto name=std::string(base)+suffix;
            const auto src=old+"/"+name;
            if(kind(src)!=Kind::missing && !clone_tree(src,stage+"/"+name,tx)) return false;
        }
        // 大文件只在同一个卷内改名。遇到重名、跨卷或写入失败时不覆盖、不删除。
        std::vector<std::string> files;
        if(!each(old,[&](const std::string& name){
            if(sidecar(name)) files.push_back(name);
            return true;
        })) return false;
        for(const auto& name:files)
            if(!move_new(old+"/"+name,root+"/cache/"+name,Kind::file)) return false;
        for(auto name:{"nup-runtime-v1","input.nup.home","shader_cache"})
            if(!move_new(old+"/"+name,root+"/cache/"+name,Kind::dir)) return false;
        for(auto name:{"network.fgw","lsfg_spirv.cache"})
            if(!move_new(old+"/"+name,root+"/"+name,Kind::file)) return false;
        for(auto name:{"logs","mods"})
            if(!move_new(old+"/"+name,root+"/"+name,Kind::dir)) return false;
    }
    if(!original.empty() && (kind(target)!=Kind::missing || std::rename(original.c_str(),target.c_str()))) return false;
    if(!mark(stage,prior==Kind::file,tx)) return false;
    tx.published=!std::rename(stage.c_str(),user.c_str());
    return tx.published;
}
}
