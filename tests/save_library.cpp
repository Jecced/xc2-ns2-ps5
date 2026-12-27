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
    fs::remove_all(tmp);
}
