// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <string>
#include <string_view>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>

namespace xc::storage {
inline constexpr char app[]="/data/homebrew/PPSA89202";
inline constexpr char legacy[]="/data/xc2-ns2-ps5";

inline std::string cache(const std::string& root) {
    return root==app ? root+"/cache" : root;
}
inline std::string config(const std::string& root) {
    return root+(root==app ? "/user/xc2ns2.ini" : "/xc2ns2.ini");
}
inline bool save_name(std::string_view name) {
    return name=="save" || name=="save-301" || name=="save-game";
}
// 明文小文件随 user 一同备份。部分传输工具会忽略空目录。
enum class Origin { invalid, installed, imported };
inline Origin origin(const std::string& root) {
    const int fd=open((root+"/user/layout-v1").c_str(),O_RDONLY|O_NOFOLLOW|O_NONBLOCK);
    if(fd<0) return Origin::invalid;
    struct stat s{};
    char tag[9]{};
    bool ok=!fstat(fd,&s) && S_ISREG(s.st_mode) && s.st_size==8 && read(fd,tag,sizeof tag)==8;
    close(fd);
    if(ok && std::string_view(tag,8)=="install\n") return Origin::installed;
    if(ok && std::string_view(tag,8)=="migrate\n") return Origin::imported;
    return Origin::invalid;
}
// 旧配置可能把默认地址写成绝对路径。保持文件原样，只在装入时重定位。
// 显式指定的其他绝对路径（例如外置盘）不受影响。
inline std::string save_path(const std::string& root,std::string path,bool imported) {
    if(root!=app) return path.empty()?root+"/save":path;
    if(path.empty()) return root+"/user/save";
    for(char& c:path) if(c=='\\') c='/';
    while(path.size()>1 && path.back()=='/') path.pop_back();
    while(path.starts_with("./")) path.erase(0,2);
    const auto old=std::string(legacy)+"/";
    const auto name=path.starts_with(old)?path.substr(old.size()):path;
    if(save_name(name)) return root+"/user/"+name;
    if(path.starts_with("/")) return path;
    // 迁移前的相对地址原本基于旧工作目录。
    if(imported && !path.starts_with("user/")) return old+path;
    return root+"/"+path;
}
}
