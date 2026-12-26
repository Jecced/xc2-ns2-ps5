// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "pack.hpp"
#include <algorithm>
#include <dirent.h>
#include <fcntl.h>
#include <unistd.h>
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
// 保留分块包与旧优先级标志。根目录选择和实际启动走同一套发现规则。
inline std::string find_nup(const std::string& root,bool validate_duplicates) {
    auto close_dir=[](DIR* d){ closedir(d); };
    std::unique_ptr<DIR,decltype(close_dir)> dir(opendir(root.c_str()),close_dir);
    if (!dir) return {};
    std::vector<std::string> candidates;
    for (;;) {
        errno=0;
        auto* e=readdir(dir.get());
        if (!e) {
            if (errno) return {};
            break;
        }
        if (e->d_name[0]=='.' || !pack::nup_name(e->d_name)) continue;
        auto path=root+"/"+e->d_name;
        struct stat st{};
        if (stat(path.c_str(),&st) || !S_ISREG(st.st_mode)) continue;
        int fd=open(path.c_str(),O_RDONLY|O_NOFOLLOW|O_NONBLOCK);
        if (fd<0) continue;
        bool match=pack::probe_nup(fd);
        close(fd);
        if (!match) continue;
        if (!validate_duplicates) return path;
        candidates.push_back(std::move(path));
    }
    if (candidates.empty()) return {};
    if (candidates.size()==1) return candidates.front();
    const auto legacy=root+"/input.nup";
    std::sort(candidates.begin(),candidates.end(),[&](const auto& a,const auto& b) {
        if ((a==legacy)!=(b==legacy)) return a==legacy;
        return a<b;
    });
    // 有多个同版本候选时，不能让破损副本挡住后面的完整包。
    for (const auto& path:candidates) {
        int fd=open(path.c_str(),O_RDONLY|O_NOFOLLOW|O_NONBLOCK);
        if (fd<0) continue;
        pack::Index checked;
        bool ok=pack::parse(fd,checked);
        close(fd);
        if (ok) return path;
    }
    return {};
}
// 独立原包版先选定存放原包的卷，避免旧分块包或散文件把存档和配置带到另一块盘。
template<size_t N>
inline const char* original_root(const char* const (&roots)[N],const char* fallback) {
    for(const char* root:roots) if(!find_nup(root,false).empty()) return root;
    return fallback;
}
inline std::string package_path(const std::string& root,bool validate_duplicates=true) {
    if (root.empty()) return {};
    const auto packed=root+"/input.xc2pack";
    const bool prefer=valid_module(root+"/prefer-nup.flag");
    struct stat s{};
    if (!prefer) {
        if (stat(packed.c_str(),&s)==0) return S_ISREG(s.st_mode)?packed:std::string{};
        if (errno!=ENOENT) return {};
    }
    auto nup=find_nup(root,validate_duplicates);
    if (!nup.empty()) return nup;
    if (!prefer || stat((root+"/input.nup").c_str(),&s)==0 || errno!=ENOENT) return {};
    return valid_module(packed)?packed:std::string{};
}
inline Paths select_input(const std::string& root,const std::string& app) {
    if (root.empty()) return {};
    const auto path=package_path(root);
    struct stat s{};
    if (!path.empty()) {
        if (stat(path.c_str(),&s) || !S_ISREG(s.st_mode) || s.st_size<128) return {};
        return {path,path};
    }
    for (auto file:{"/input.nup","/input.xc2pack"})
        if (stat((root+file).c_str(),&s)==0 || errno!=ENOENT) return {};
    return locate(directory(app+"/game")?app:root);
}
}
