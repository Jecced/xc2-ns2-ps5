// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "seek.hpp"
#include <string_view>
namespace xc::pack {
// 共享只读文件描述符。每类使用自己的解码器、锁和临时定位文件。
struct Readers {
    Reader main,audio,addon,other;
    Readers(int fd,const std::string& path):
        main(fd,path+".main",2048ull<<20,1),audio(fd,path+".audio",768ull<<20,2,64ull<<20),
        addon(fd,path+".addon",1024ull<<20,2),other(fd,path+".other",256ull<<20,2) {}
    Reader& select(bool extra,std::string_view name) {
        if (extra) return addon;
        if (name=="bf2.ard") return main;
        if (name.ends_with(".pck") || name.starts_with("sound/")) return audio;
        return other;
    }
    uint64_t history() const {
        return main.scratch_bytes()+audio.scratch_bytes()+addon.scratch_bytes()+other.scratch_bytes();
    }
};
}
