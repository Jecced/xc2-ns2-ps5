// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "seek.hpp"
#include <string_view>
namespace xc::pack {
// 共享只读文件描述符。每类使用自己的解码器、锁和临时定位文件。
struct Readers {
    Reader main,audio,voice,effects,addon,other;
    const bool split;
    Readers(int fd,const std::string& path,bool separate=false):
        main(fd,path+".main",2048ull<<20,1),
        audio(fd,path+".audio",(separate?320ull:768ull)<<20,2,(separate?8ull:64ull)<<20),
        voice(fd,path+".voice",320ull<<20,2,8ull<<20),
        effects(fd,path+".effects",128ull<<20,2,8ull<<20),
        addon(fd,path+".addon",1024ull<<20,2),other(fd,path+".other",256ull<<20,2),split(separate) {}
    Reader& select(bool extra,std::string_view name) {
        if (extra) return addon;
        if (name=="bf2.ard") return main;
        if (split && name.starts_with("sound/") && name.ends_with(".pck")) {
            if (name.starts_with("sound/music")) return audio;
            if (name=="sound/se.pck" || name=="sound/system.pck") return effects;
            return voice;
        }
        if (name.ends_with(".pck") || name.starts_with("sound/")) return audio;
        return other;
    }
    uint64_t history() const {
        return main.scratch_bytes()+audio.scratch_bytes()+voice.scratch_bytes()+
               effects.scratch_bytes()+addon.scratch_bytes()+other.scratch_bytes();
    }
    uint64_t pressure() const {
        return main.pressure_events()+audio.pressure_events()+voice.pressure_events()+
               effects.pressure_events()+addon.pressure_events()+other.pressure_events();
    }
    uint64_t resident() const {
        return main.resident_history()+audio.resident_history()+voice.resident_history()+
               effects.resident_history()+addon.resident_history()+other.resident_history();
    }
    uint64_t spilled() const {
        return main.spilled_history()+audio.spilled_history()+voice.spilled_history()+
               effects.spilled_history()+addon.spilled_history()+other.spilled_history();
    }
};
}
