// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "menu_defaults.hpp"
#include "nxrt/config.h"
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <string>
#include <string_view>
#include <sys/stat.h>
#include <unistd.h>

namespace xc::ps5 {
// 菜单在暂停期间调用。先合并所有页面，再一次性替换配置，失败时保持当前设置。
inline bool restore_menu_settings() {
    const auto path=nxrt::config_file_path();
    if (path.empty()) return false;
    std::string original;
    struct stat before{};
    const int input=open(path.c_str(),O_RDONLY|O_NOFOLLOW|O_NONBLOCK);
    if (input<0) {
        if (errno!=ENOENT) return false;
    } else {
        struct Close { int fd; ~Close(){close(fd);} } closer{input};
        if (fstat(input,&before) || !S_ISREG(before.st_mode) || before.st_size<0 ||
            before.st_size>1024*1024) return false;
        original.resize(size_t(before.st_size));
        for (size_t n=0;n<original.size();) {
            const auto got=read(input,original.data()+n,original.size()-n);
            if (got<0 && errno==EINTR) continue;
            if (got<=0) return false;
            n+=size_t(got);
        }
        if (original.find('\0')!=std::string::npos) return false;
    }
    std::string patch;
    std::string_view group;
    auto append=[&](auto& rows) {
        for (const auto& item:rows) {
            if (group!=item.section) {
                group=item.section;
                patch+='['; patch+=group; patch+="]\n";
            }
            patch+=item.key; patch+=" = "; patch+=item.value; patch+='\n';
        }
    };
    append(display_defaults);
    append(menu_defaults);
    const auto merged=nxrt::ini_merge(original,patch);
    auto temp=path+".restore.XXXXXX";
    const int output=mkstemp(temp.data());
    if (output<0) return false;
    size_t n=0;
    while (n<merged.size()) {
        auto sent=write(output,merged.data()+n,merged.size()-n);
        if (sent<0 && errno==EINTR) continue;
        if (sent<=0) break;
        n+=size_t(sent);
    }
    bool ok=n==merged.size() && fsync(output)==0;
    if (close(output)) ok=false;
    // 不覆盖读取期间被更换、扩写或重定向的配置文件。
    struct stat now{};
    if (input<0) ok=ok && lstat(path.c_str(),&now)<0 && errno==ENOENT;
    else ok=ok && !lstat(path.c_str(),&now) && now.st_dev==before.st_dev &&
        now.st_ino==before.st_ino && now.st_size==before.st_size && now.st_mtime==before.st_mtime;
    if (!ok || std::rename(temp.c_str(),path.c_str())) {
        unlink(temp.c_str());
        return false;
    }
    for (auto item:display_defaults) nxrt::config_set(item.section,item.key,item.value);
    for (auto item:menu_defaults) nxrt::config_set(item.section,item.key,item.value);
    return true;
}
}
