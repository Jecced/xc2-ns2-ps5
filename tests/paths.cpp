// SPDX-License-Identifier: GPL-3.0-or-later
#include "../engine/paths.hpp"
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
    std::ofstream(root/"input.nup")<<std::string(128,'x');
    assert(xc::host::select_input(root,root).romfs==(root/"input.nup").string());
    std::ofstream(root/"input.xc2pack").put('x');
    assert(xc::host::select_input(root,root).exefs.empty());
    std::ofstream(root/"input.xc2pack")<<std::string(128,'x');
    assert(xc::host::select_input(root,root).romfs==(root/"input.xc2pack").string());
    std::ofstream(root/"prefer-nup.flag")<<"1";
    assert(xc::host::select_input(root,root).romfs==(root/"input.nup").string());
    std::ofstream(root/"input.nup").put('x');
    assert(xc::host::select_input(root,root).romfs.empty());
    std::ofstream(p1/"exefs/main").close();
    assert(locate(root).exefs.empty());
    fs::remove_all(root);
}
