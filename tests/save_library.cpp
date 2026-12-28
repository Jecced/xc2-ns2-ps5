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
    // 模拟旧版已确认、还未执行的删除。升级只清空请求，复启不重试。
    auto otherRoot=fs::path(tmp)/"fresh",profile=otherRoot/"account"/std::string(32,'3');
    auto progress=profile/"bf2savefile.sav",options=profile/"bf2option.sav";
    auto history=fs::path(otherRoot.string()+".xc2-history")/profile.filename();
    fs::create_directories(profile);
    fs::create_directories(history);
    std::ofstream(options)<<"settings";
    std::ofstream(progress)<<"chapter 3";
    lib.boot(otherRoot.string());
    const auto entry=lib.current;
    const auto owner=lib.select(entry).owner;
    const uint64_t revision[]={entry.inode,entry.size,uint64_t(entry.modified),entry.nanos};
    Bytes old;
    assert(current_bytes(progress.string(),old));
    const uint64_t legacy[]={UINT64_MAX,fingerprint(old),fingerprint({reinterpret_cast<const uint8_t*>(revision),sizeof revision})};
    assert(xc::save_cache((history/"restore").c_str(),{0x5843325356410001ull,owner,0},
        {reinterpret_cast<const uint8_t*>(legacy),sizeof legacy})!=xc::WriteResult::failed);
    Library reload;
    reload.boot(otherRoot.string());
    assert(reload.result==Result::cancelled && !reload.pending.id && reload.list.empty());
    assert(reload.current==entry && read_all(progress)=="chapter 3" && read_all(options)=="settings");
    lib.boot(otherRoot.string());
    assert(lib.result==Result::idle && !lib.pending.id && lib.has_current());
    lib.schedule(UINT64_MAX);
    assert(lib.result==Result::changed && !lib.pending.id);

    lib.backup();
    assert(lib.result==Result::saved && lib.list.size()==1);
    auto saved=lib.select(lib.list.at(0));
    std::ofstream(progress)<<"new game";
    lib.schedule(saved.row.id);
    lib.remove_backup(saved);
    assert(lib.result==Result::changed && lib.pending.id && lib.list.size()==1);
    // 自动备份失败时不得覆盖现有进度，下次启动也不重试。
    fs::create_directory(history/"5.xc2save");
    lib.boot(otherRoot.string());
    assert(lib.result==Result::error && read_all(progress)=="new game" && !lib.pending.id);
    fs::remove(history/"5.xc2save");
    lib.boot(otherRoot.string());
    assert(lib.result==Result::idle && read_all(progress)=="new game");
    lib.backup();
    // 即使进度已丢失，备份仍可恢复。新进度出现时取消恢复。
    fs::remove(progress);
    lib.boot(otherRoot.string());
    assert(lib.available && !lib.has_current() && lib.list.size()==2);
    lib.schedule(saved.row.id);
    std::ofstream(progress)<<"newer game";
    lib.boot(otherRoot.string());
    assert(lib.result==Result::changed && read_all(progress)=="newer game");
    fs::remove(progress);
    lib.schedule(saved.row.id);
    reload.boot(otherRoot.string());
    assert(reload.result==Result::restored && read_all(progress)=="chapter 3" && read_all(options)=="settings");
    assert(reload.list.size()==2 && !reload.pending.id);
    reload.remove_backup(saved);
    assert(reload.result==Result::removed && reload.list.size()==1 && !fs::exists(history/"2.xc2save"));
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
