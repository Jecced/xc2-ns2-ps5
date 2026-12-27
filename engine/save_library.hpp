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
enum class Result { idle, saved, scheduled, cancelled, restored, changed, busy, invalid, error };
struct Entry {
    uint64_t id{},size{};
    std::time_t modified{};
    bool automatic() const { return id%2; }
};
struct Request {
    uint64_t id{},expected{},target{};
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
            if(absent(candidate+"/bf2savefile.sav")) continue;
            // 未能唯一确定账号时禁止跨账号备份和恢复。
            if(!uid.empty()) return false;
            uid=name;
        }
        if(uid.empty()) return false;
        owner=fingerprint({reinterpret_cast<const uint8_t*>(uid.data()),uid.size()});
        profile=accounts+"/"+uid;
        file=profile+"/bf2savefile.sav";
        folder=base+".xc2-history/"+uid;
        if(!stable() || !ordinary(file,current)) return false;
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
            if(r.ec!=std::errc{} || r.ptr!=end || !e.id || name!=std::to_string(e.id)+".xc2save") continue;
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
        if(!absent(path(id)) || save_cache(path(id).c_str(),{format,owner,id},data)==WriteResult::failed) return false;
        Bytes verify;
        return snapshot(id,verify) && verify==data;
    }
    bool record(Request q) {
        if(save_cache((folder+"/restore").c_str(),{format,owner,0},
                      {reinterpret_cast<const uint8_t*>(&q),sizeof q})==WriteResult::failed) return false;
        pending=q;
        return true;
    }
    Result apply() {
        if(!pending.id) return Result::idle;
        auto q=pending;
        Bytes old,target;
        // 请求限一次。任何中断都不能在未来某次启动中覆盖新进度。
        if(!record({})) return Result::error;
        if(!snapshot(q.id,target) || fingerprint(target)!=q.target) return Result::invalid;
        if(!current_bytes(file,old) || fingerprint(old)!=q.expected) return Result::changed;
        if(old==target) return Result::restored;
        if(!archive(old,true) || !stable()) return Result::error;
        Bytes check;
        if(!current_bytes(file,check) || check!=old) return Result::changed;
        if(replace_file(file.c_str(),target)==WriteResult::failed) return Result::error;
        return current_bytes(file,check) && check==target ? Result::restored : Result::error;
    }
    template<class Action> void run(Action action) noexcept {
        try {
            std::unique_lock lock(transaction,std::try_to_lock);
            if(!lock) {result=Result::busy;return;}
            if(!discover()) {result=Result::invalid;return;}
            result=action();
            if(result==Result::saved || result==Result::restored) discover();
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
            if(owner!=expected || pending.id) return Result::changed;
            Bytes old,target;
            if(!current_bytes(file,old) || !snapshot(id,target)) return Result::invalid;
            return record({id,fingerprint(old),fingerprint(target)})?Result::scheduled:Result::error;
        });
    }
    void cancel() noexcept {
        run([&]{return record({})?Result::cancelled:Result::error;});
    }
};
inline Library library;
}
