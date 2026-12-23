// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cerrno>
#include <string>
#include <sys/stat.h>

namespace xc::host {
struct Paths { std::string exefs,romfs; };
inline bool directory(const std::string& path) {
    struct stat s{};
    return stat(path.c_str(),&s)==0 && S_ISDIR(s.st_mode);
}
inline bool valid_module(const std::string& path) {
    struct stat s{};
    return stat(path.c_str(),&s)==0 && S_ISREG(s.st_mode) && s.st_size>0;
}
// 只认完整的同一套目录。已有 Program 1 时，禁止悄悄落到另一版本。
inline Paths locate(const std::string& root) {
    if (root.empty()) return {};
    std::string base=root+"/game";
    if (directory(base+"/program/1")) base+="/program/1";
    Paths p{base+"/exefs",base+"/romfs"};
    if (!directory(p.romfs)) return {};
    for (auto file:{"rtld","main","subsdk0","subsdk1","subsdk2","subsdk3","sdk"})
        if (!valid_module(p.exefs+"/"+file)) return {};
    return p;
}
// 分块包优先，其次为原包。存在但损坏时禁止静默切换到其他输入。
inline Paths select_input(const std::string& root,const std::string& app) {
    for (auto file:{"/input.xc2pack","/input.nup"}) {
        const auto path=root+file;
        struct stat s{};
        if (stat(path.c_str(),&s)==0) {
            if (!S_ISREG(s.st_mode) || s.st_size<128) return {};
            return {path,path};
        }
        if (errno!=ENOENT) return {};
    }
    return locate(directory(app+"/game")?app:root);
}
}
