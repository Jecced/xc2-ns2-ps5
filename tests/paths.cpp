// SPDX-License-Identifier: GPL-3.0-or-later
#include "../engine/paths.hpp"
#include "package_fixture.hpp"
#include <cassert>
#include <filesystem>
#include <fstream>
#include <unistd.h>

int main() {
    namespace fs=std::filesystem;
    using xc::host::locate;
    auto root=fs::temp_directory_path()/("xc-layout-"+std::to_string(getpid()));
    assert(fs::create_directory(root));
    auto game=root/"game", p1=game/"program/1";
    assert(locate(root).exefs.empty());
    auto layout=[](const fs::path& path) {
        fs::create_directories(path/"romfs");
        fs::create_directories(path/"exefs");
        for (auto file:{"rtld","main","subsdk0","subsdk1","subsdk2","subsdk3","sdk"})
            std::ofstream(path/"exefs"/file).put('x');
    };
    layout(game);
    assert(locate(root).romfs==(game/"romfs").string());
    assert(fs::create_directories(p1));
    assert(locate(root).exefs.empty());
    layout(p1);
    assert(locate(root).exefs==(p1/"exefs").string());
    assert(xc::host::select_input(root,root).exefs==(p1/"exefs").string());
    std::ofstream(root/"input.nup").put('x');
    assert(xc::host::select_input(root,root).exefs.empty());
    auto emit=[&](const fs::path& path,const xc::fixture::Bytes& data) {
        std::ofstream f(path,std::ios::binary);
        f.write(reinterpret_cast<const char*>(data.data()),data.size());
        assert(f.good());
    };
    auto bytes=xc::fixture::fixture();
    auto moved=root/"异度之刃 2 Switch 2 Edition.NuP";
    auto chosen=[&] { return xc::host::select_input(root,root).romfs; };
    fs::create_directory(root/"folder.nup");
    emit(root/"folder.nup"/"nested.nup",bytes);
    emit(root/"other.nup.downloading",bytes);
    emit(root/".hidden.nup",bytes);
    fs::create_symlink(root/".hidden.nup",root/"link.nup");
    auto wrong=bytes;
    xc::fixture::put(wrong,xc::fixture::pkg,1ull);
    emit(root/"000-other.nup",wrong);
    wrong=bytes;
    xc::fixture::put(wrong,xc::fixture::pkg+20,10u);
    emit(root/"001-version.NUP",wrong);
    wrong=bytes;
    wrong.resize(wrong.size()-1);
    emit(root/"002-truncated.nup",wrong);
    assert(chosen().empty());
    emit(moved,bytes);
    assert(chosen()==moved.string());
    assert(!xc::host::package_path(root,false).empty());
    assert(xc::pack::cache_prefix(chosen())==(root/"input.nup").string());
    assert(xc::pack::cache_prefix("Game.NUP")=="input.nup");
    assert(xc::pack::cache_prefix("input.xc2pack")=="input.xc2pack");
    auto earlier=root/"another.NUP";
    emit(earlier,bytes);
    assert(chosen()==earlier.string());
    wrong=bytes;
    xc::fixture::put(wrong,xc::fixture::dir+12,0u);
    emit(root/"input.nup",wrong);
    emit(earlier,wrong);
    assert(chosen()==moved.string());
    emit(earlier,bytes);
    emit(root/"input.nup",bytes);
    assert(xc::host::select_input(root,root).romfs==(root/"input.nup").string());
    std::ofstream(root/"input.xc2pack").put('x');
    assert(xc::host::select_input(root,root).exefs.empty());
    std::ofstream(root/"input.xc2pack")<<std::string(128,'x');
    assert(xc::host::select_input(root,root).romfs==(root/"input.xc2pack").string());
    std::ofstream(root/"prefer-nup.flag")<<"1";
    assert(xc::host::select_input(root,root).romfs==(root/"input.nup").string());
    fs::remove(earlier);
    fs::remove(moved);
    std::ofstream(root/"input.nup").put('x');
    assert(xc::host::select_input(root,root).romfs.empty());
    std::ofstream(p1/"exefs/main").close();
    assert(locate(root).exefs.empty());
    fs::remove_all(root);
}
