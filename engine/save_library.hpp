// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "save_lock.hpp"
#include <xc/runtime.hpp>
#include <algorithm>
#include <charconv>
#include <cerrno>
#include <ctime>
#include <dirent.h>
#include <fcntl.h>
#include <memory>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

namespace xc::saves {
enum class Result { idle, saved, scheduled, cancelled, restored, deleted, removed, changed, busy, invalid, error };
struct Entry {
    uint64_t id{},size{};
    std::time_t modified{};
    uint64_t inode{},nanos{};
    bool operator==(const Entry&) const =default;
    bool automatic() const { return id%2; }
};
struct Selection {
    uint64_t owner{};
    Entry row{};
};
struct Request {
    uint64_t id{},expected{},target{};
    // 保持旧版恢复记录的三字段布局。全 1 不作为备份编号分配。
    bool deleting() const { return id==UINT64_MAX; }
};
using Bytes=std::vector<uint8_t>;
inline uint64_t fingerprint(std::span<const uint8_t> data) {
    uint64_t hash=1469598103934665603ull;
    for(uint8_t v:data) hash=(hash^v)*1099511628211ull;
    return hash;
}
inline bool directory(const std::string& path,bool create=false) {
    struct stat s{};
    if(create && ::mkdir(path.c_str(),0700) && errno!=EEXIST) return false;
    return !::lstat(path.c_str(),&s) && S_ISDIR(s.st_mode);
}
inline bool absent(const std::string& path) {
    struct stat s{};
    return ::lstat(path.c_str(),&s) && errno==ENOENT;
}
inline bool ordinary(const std::string& path,Entry& e,uint64_t prefix=0) {
    struct stat s{};
    if(::lstat(path.c_str(),&s) || !S_ISREG(s.st_mode) || s.st_size<=int64_t(prefix) ||
       s.st_size>int64_t(prefix+(32u<<20))) return false;
    e.size=uint64_t(s.st_size)-prefix;e.modified=s.st_mtime;
    e.inode=s.st_ino;e.nanos=s.st_mtim.tv_nsec;
    return true;
}
inline bool current_bytes(const std::string& file,Bytes& bytes) {
    Entry e{};
    if(!ordinary(file,e)) return false;
    bytes.resize(e.size);
    int fd=::open(file.c_str(),O_RDONLY|O_NOFOLLOW);
    if(fd<0) return false;
    size_t i=0;
    while(i<bytes.size()) {
        auto n=::read(fd,bytes.data()+i,bytes.size()-i);
        if(n<0 && errno==EINTR) continue;
        if(n<=0) break;
        i+=size_t(n);
    }
    uint8_t extra{};
    bool ok=i==bytes.size() && ::read(fd,&extra,1)==0;
    return ::close(fd)==0 && ok;
}
struct Library {
    std::string base;
    Entry current{};
    std::vector<Entry> list;
    Request pending{};
    Result result=Result::idle;
    bool available=false;
    bool has_current() const { return available && current.size!=0; }
    Selection select(const Entry& row) const { return {owner,row}; }
private:
    std::string profile,file,folder;
    uint64_t owner{};
    static constexpr uint64_t format=0x5843325356410001ull;
    std::string path(uint64_t id) const {
        return folder+"/"+std::to_string(id)+".xc2save";
    }
    bool stable() const {
        return directory(profile) && absent(profile+".commit");
    }
    bool discover() {
        current={};list.clear();pending={};available=false;
        while(!base.empty() && base.back()=='/') base.pop_back();
        if(base.empty() || !directory(base)) return false;
        const auto accounts=base+"/account";
        if(!directory(accounts)) return false;
        using Dir=std::unique_ptr<DIR,int(*)(DIR*)>;
        Dir dir(::opendir(accounts.c_str()),::closedir);
        if(!dir) return false;
        std::string uid;
        for(;;) {
            errno=0;
            auto* d=::readdir(dir.get());
            if(!d) {if(errno) return false; break;}
            std::string name=d->d_name;
            if(name.size()!=32 || name.find_first_not_of("0123456789abcdefABCDEF")!=std::string::npos) continue;
            const auto candidate=accounts+"/"+name;
            if(!directory(candidate)) return false;
            // 删除当前进度后仍要能从本账号的备份恢复。
            if(absent(candidate+"/bf2savefile.sav") && absent(base+".xc2-history/"+name)) continue;
            // 未能唯一确定账号时禁止跨账号备份和恢复。
            if(!uid.empty()) return false;
            uid=name;
        }
        if(uid.empty()) return false;
        owner=fingerprint({reinterpret_cast<const uint8_t*>(uid.data()),uid.size()});
        profile=accounts+"/"+uid;
        file=profile+"/bf2savefile.sav";
        folder=base+".xc2-history/"+uid;
        if(!stable() || (!absent(file) && !ordinary(file,current))) return false;
        if(absent(base+".xc2-history")) return available=true;
        if(!directory(base+".xc2-history")) return false;
        if(absent(folder)) return available=true;
        if(!directory(folder)) return false;
        Dir history(::opendir(folder.c_str()),::closedir);
        if(!history) return false;
        for(;;) {
            errno=0;
            auto* d=::readdir(history.get());
            if(!d) {if(errno) return false;break;}
            std::string name=d->d_name;
            if(!name.ends_with(".xc2save") || name.size()<=8) continue;
            Entry e{};
            const char* end=name.data()+name.size()-8;
            auto r=std::from_chars(name.data(),end,e.id);
            if(r.ec!=std::errc{} || r.ptr!=end || !e.id || e.id==UINT64_MAX || name!=std::to_string(e.id)+".xc2save") continue;
            if(ordinary(path(e.id),e,cache_header_size)) list.push_back(e);
        }
        std::sort(list.begin(),list.end(),[](auto a,auto b){return a.id>b.id;});
        const auto request=folder+"/restore";
        if(!absent(request)) {
            Entry e{};
            Request q{};
            if(!ordinary(request,e,cache_header_size) || e.size!=sizeof q ||
               !load_cache(request.c_str(),{format,owner,0},{reinterpret_cast<uint8_t*>(&q),sizeof q})) return false;
            pending=q;
        }
        return available=true;
    }
    bool snapshot(uint64_t id,Bytes& out) const {
        Entry row{};
        if(!id || !ordinary(path(id),row,cache_header_size)) return false;
        out.resize(row.size);
        return load_cache(path(id).c_str(),{format,owner,id},out);
    }
    bool archive(const Bytes& data,bool automatic) {
        if(!directory(base+".xc2-history",true) || !directory(folder,true)) return false;
        uint64_t n=list.empty()?0:list.front().id;
        if(n>=UINT64_MAX-3) return false;
        const uint64_t id=(n/2+1)*2+unsigned(automatic);
        if(id==UINT64_MAX || !absent(path(id)) || save_cache(path(id).c_str(),{format,owner,id},data)==WriteResult::failed) return false;
        Bytes verify;
        return snapshot(id,verify) && verify==data;
    }
    bool record(Request q) {
        if(save_cache((folder+"/restore").c_str(),{format,owner,0},
                      {reinterpret_cast<const uint8_t*>(&q),sizeof q})==WriteResult::failed) return false;
        pending=q;
        return true;
    }
    // 同样的内容再次落盘也算新存档。用文件身份和写入时间约束删除请求。
    static uint64_t revision(const Entry& e) {
        const uint64_t v[]={e.inode,e.size,uint64_t(e.modified),e.nanos};
        return fingerprint({reinterpret_cast<const uint8_t*>(v),sizeof v});
    }
    bool unchanged(const Bytes& data) const {
        Entry now;
        Bytes disk;
        return stable() && ordinary(file,now) && now==current && current_bytes(file,disk) && disk==data;
    }
    Result apply() {
        if(!pending.id) return Result::idle;
        auto q=pending;
        Bytes old,target;
        // 请求限一次。任何中断都不能在未来某次启动中覆盖新进度。
        if(!record({})) return Result::error;
        if(q.deleting()) {
            if(!has_current() || revision(current)!=q.target ||
               !current_bytes(file,old) || fingerprint(old)!=q.expected) return Result::changed;
            if(!archive(old,true)) return Result::error;
            if(!unchanged(old)) return Result::changed;
            // 只移除已经备份并回读验证过的进度文件，保留账号和游戏选项。
            return ::unlink(file.c_str())==0 ? Result::deleted : Result::error;
        }
        if(!snapshot(q.id,target) || fingerprint(target)!=q.target) return Result::invalid;
        if(has_current()) {
            if(!q.expected || !current_bytes(file,old) || fingerprint(old)!=q.expected) return Result::changed;
            if(old==target) return Result::restored;
            if(!archive(old,true)) return Result::error;
            if(!unchanged(old)) return Result::changed;
        } else if(q.expected || !stable() || !absent(file)) return Result::changed;
        Bytes check;
        if(replace_file(file.c_str(),target)==WriteResult::failed) return Result::error;
        return current_bytes(file,check) && check==target ? Result::restored : Result::error;
    }
    template<class Action> void run(Action action) noexcept {
        try {
            std::unique_lock lock(transaction,std::try_to_lock);
            if(!lock) {result=Result::busy;return;}
            if(!discover()) {result=Result::invalid;return;}
            result=action();
            if(result==Result::saved || result==Result::restored || result==Result::deleted ||
               result==Result::removed) discover();
        } catch(...) {available=false;result=Result::error;}
    }
public:
    void boot(std::string root) noexcept {
        base=std::move(root);
        run([&]{return apply();});
    }
    void refresh() noexcept {
        run([&]{return result==Result::busy || result==Result::invalid?Result::idle:result;});
    }
    void backup() noexcept {
        run([&]{
            Bytes b;
            return current_bytes(file,b) && archive(b,false)?Result::saved:Result::error;
        });
    }
    void schedule(uint64_t id) noexcept {
        const auto expected=owner;
        run([&]{
            if(owner!=expected || pending.id || id==UINT64_MAX) return Result::changed;
            Bytes old,target;
            if((has_current() && !current_bytes(file,old)) || !snapshot(id,target)) return Result::invalid;
            const auto prior=has_current()?fingerprint(old):0;
            if(has_current() && !prior) return Result::invalid;
            return record({id,prior,fingerprint(target)})?Result::scheduled:Result::error;
        });
    }
    void schedule_delete(Selection selected) noexcept {
        run([&]{
            if(owner!=selected.owner || pending.id || !has_current() || selected.row!=current)
                return Result::changed;
            Bytes old;
            if(!current_bytes(file,old) || !unchanged(old)) return Result::changed;
            if(!directory(base+".xc2-history",true) || !directory(folder,true)) return Result::error;
            return record({UINT64_MAX,fingerprint(old),revision(current)})?Result::scheduled:Result::error;
        });
    }
    void remove_backup(Selection selected) noexcept {
        run([&]{
            const auto& row=selected.row;
            if(owner!=selected.owner || pending.id || !row.id ||
               std::find(list.begin(),list.end(),row)==list.end()) return Result::changed;
            Entry disk{row.id};
            const auto name=path(row.id);
            if(!stable() || !ordinary(name,disk,cache_header_size) || disk!=row) return Result::changed;
            return ::unlink(name.c_str())==0 ? Result::removed : Result::error;
        });
    }
    void cancel() noexcept {
        const auto expected=owner,request=pending.id;
        run([&]{
            if(expected!=owner || !request || request!=pending.id) return Result::changed;
            return record({})?Result::cancelled:Result::error;
        });
    }
};
inline Library library;
}
