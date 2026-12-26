// SPDX-License-Identifier: GPL-3.0-or-later
// 只在转换器已经输出的主模块函数上插入宿主回调，保留游戏的消息队列与字体。
#pragma once
#include "clang.hpp"
#include "lift.hpp"
#include <stdexcept>
namespace xc::compiler {
inline size_t attach_captions(const NativeSites& sites,uint64_t start,std::vector<std::string>& code,
                              std::string& declaration) {
    const auto it=sites.captions.find(start);
    if(it==sites.captions.end()) return 0;
    for(const auto& rule:it->second) {
        const auto first=(rule.pc-start)/4;
        if(rule.pc<start || (rule.pc&3) || first>=code.size() || !rule.length || rule.length>code.size()-first)
            throw std::runtime_error("invalid caption range");
        auto text=code[first];
        for(size_t n=1;n<rule.length;n++) text+="\n  "+code[first+n];
        if(source_digest({reinterpret_cast<const uint8_t*>(text.data()),text.size()})!=rule.expected ||
           (!rule.retain && rule.length!=1)) throw std::runtime_error("caption site mismatch");
        if(!rule.retain) code[first].clear();
        code[first].insert(0,rule.before);
        code[first+rule.length-1]+=rule.after;
    }
    if(start==0x10e1c0) {
        if(sites.cue.empty()) throw std::runtime_error("missing cue helper");
        declaration+="extern \"C\" void f_710010df10(Ctx*);\n"+sites.cue+"\n";
    } else if(start==0x113520 || start==0x112880) {
        declaration+="extern \"C\" uint32_t xc_voice_edge(uint32_t,uint64_t,uint32_t);\n"
                     "extern \"C\" void xc_voice_cursor(float,float);\n";
    } else declaration+="extern \"C\" uint32_t xc_native_caption(uint32_t,uint64_t);\n";
    return it->second.size();
}
}
