// SPDX-License-Identifier: GPL-3.0-or-later
#include "../engine/save_library.hpp"
#include <cassert>
#include <filesystem>
#include <fstream>
#include <thread>
namespace fs=std::filesystem;
using namespace xc::saves;
static std::string read_all(const fs::path& path) {
    std::ifstream in(path,std::ios::binary);
    return {std::istreambuf_iterator<char>(in),{}};
}
int main() {
    char tmp[]="/tmp/xc-save-XXXXXX";
    assert(mkdtemp(tmp));
    auto root=fs::path(tmp)/"save",uid=root/"account"/std::string(32,'1');
    fs::create_directories(uid);
    auto file=uid/"bf2savefile.sav",opt=uid/"bf2option.sav";
    auto folder=fs::path(root.string()+".xc2-history")/uid.filename();
    Library lib;
    lib.boot(root.string());
    assert(!lib.available && !fs::exists(folder));
    std::ofstream(opt)<<"opt";
    std::ofstream(file)<<"a";
    lib.refresh();assert(lib.available && !lib.current.id && lib.list.empty());
    lib.backup();
    assert(lib.result==Result::saved && lib.list.size()==1 && !lib.list.front().automatic());
    auto id=lib.list.front().id;
    auto snap=folder/(std::to_string(id)+".xc2save");
    std::ofstream(file)<<"b";
    lib.schedule(id);
    assert(lib.pending.id==id && read_all(file)=="b");
    lib.cancel();
    lib.boot(root.string());
    assert(!lib.pending.id && read_all(file)=="b");
    lib.schedule(id);
    std::ofstream(file)<<"new";
    lib.boot(root.string());
    assert(lib.result==Result::changed && read_all(file)=="new" && !lib.pending.id);
    lib.schedule(id);
    lib.boot(root.string());
    assert(lib.result==Result::restored && read_all(file)=="a" && read_all(opt)=="opt");
    assert(lib.list.size()==2 && lib.list.front().automatic());
    lib.schedule(lib.list.front().id);
    lib.boot(root.string());
    assert(read_all(file)=="new" && read_all(opt)=="opt");
    lib.schedule(id);
    std::ofstream(snap,std::ios::app)<<"bad";
    lib.boot(root.string());
    assert(lib.result==Result::invalid && read_all(file)=="new" && !lib.pending.id);
    lib.schedule(id);assert(!lib.pending.id);
    std::ofstream(uid.string()+".commit")<<"W";
    lib.backup();assert(!lib.available);
    fs::remove(uid.string()+".commit");
    fs::create_symlink(file,folder/"999.xc2save");
    lib.refresh();lib.schedule(999);assert(!lib.pending.id);
    auto other=root/"account"/std::string(32,'2');
    fs::create_directory(other);std::ofstream(other/file.filename())<<"other";
    lib.refresh();assert(!lib.available);
    fs::remove(other/file.filename());
    lib.refresh();assert(lib.available);
    {
        std::lock_guard lock(transaction);
        std::thread task([&]{lib.backup();});task.join();
        assert(lib.result==Result::busy);
    }
    fs::remove(file);fs::create_symlink(opt,file);lib.backup();
    assert(!lib.available && read_all(opt)=="opt");
    // 新账号还没有备份，删除进度也必须先创建历史目录。
    auto otherRoot=fs::path(tmp)/"fresh",profile=otherRoot/"account"/std::string(32,'3');
    auto progress=profile/"bf2savefile.sav",options=profile/"bf2option.sav";
    auto history=fs::path(otherRoot.string()+".xc2-history")/profile.filename();
    fs::create_directories(profile);
    std::ofstream(options)<<"settings";
    std::ofstream(progress)<<"chapter 1";
    lib.boot(otherRoot.string());
    Library reload;
    auto erase=[&] {
        lib.refresh();lib.schedule_delete(lib.select(lib.current));
        assert(lib.result==Result::scheduled && lib.pending.deleting() && fs::exists(progress));
    };
    erase();
    lib.cancel();
    lib.boot(otherRoot.string());
    assert(!lib.pending.id && read_all(progress)=="chapter 1" && lib.list.empty());
    auto outdated=lib.select(lib.current);
    std::ofstream(progress)<<"chapter 2 changed";
    lib.schedule_delete(outdated);
    assert(lib.result==Result::changed && !lib.pending.id);
    erase();
    std::ofstream(progress)<<"chapter 3";
    lib.boot(otherRoot.string());
    assert(lib.result==Result::changed && read_all(progress)=="chapter 3" && !lib.pending.id);
    erase();
    fs::rename(progress,profile/"old");
    std::ofstream(progress)<<"chapter 3";
    lib.boot(otherRoot.string());
    assert(lib.result==Result::changed && read_all(progress)=="chapter 3");
    // 自动备份路径被占用时不得删除，下一次启动也不重试这次请求。
    erase();
    fs::create_directory(history/"3.xc2save");
    lib.boot(otherRoot.string());
    assert(lib.result==Result::error && read_all(progress)=="chapter 3" && !lib.pending.id);
    fs::remove(history/"3.xc2save");
    lib.boot(otherRoot.string());
    assert(lib.has_current() && lib.list.empty());
    erase();
    reload.boot(otherRoot.string());
    assert(reload.result==Result::deleted && !fs::exists(progress) && read_all(options)=="settings");
    assert(reload.available && !reload.has_current() && reload.list.size()==1 && reload.list[0].automatic());
    lib.boot(otherRoot.string());
    auto saved=lib.select(lib.list.at(0));
    lib.schedule(saved.row.id);
    lib.remove_backup(saved);
    assert(lib.result==Result::changed && lib.pending.id && lib.list.size()==1);
    std::ofstream(progress)<<"new game";
    lib.boot(otherRoot.string());
    assert(lib.result==Result::changed && read_all(progress)=="new game");
    erase();lib.boot(otherRoot.string());
    assert(!lib.has_current() && lib.list.size()==2);
    lib.schedule(saved.row.id);
    reload.boot(otherRoot.string());
    assert(reload.result==Result::restored && read_all(progress)=="chapter 3" && read_all(options)=="settings");
    assert(reload.list.size()==2 && !reload.pending.id);
    reload.remove_backup(saved);
    assert(reload.result==Result::removed && reload.list.size()==1 && !fs::exists(history/"3.xc2save"));
    reload.remove_backup(saved);
    assert(reload.result==Result::changed && reload.list.size()==1);
    auto last=reload.select(reload.list[0]);
    last.owner^=1;
    reload.remove_backup(last);
    assert(reload.result==Result::changed && reload.list.size()==1);
    last=reload.select(reload.list[0]);
    const auto location=history/(std::to_string(last.row.id)+".xc2save");
    fs::remove(location);
    fs::create_symlink(progress,location);
    reload.remove_backup(last);
    assert(reload.result==Result::changed && fs::is_symlink(location));
    assert(read_all(progress)=="chapter 3" && read_all(options)=="settings");
    fs::remove_all(tmp);
}
