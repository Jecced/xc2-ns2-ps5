// SPDX-License-Identifier: GPL-3.0-or-later
// 从异常调用点还原恢复入口，区分返回到捕获函数的处理和仅触发终止的清理路径。
#pragma once
#include "nx_slots.hpp"
#include "nx_exception.hpp"
#include <set>
#include <string_view>
namespace xc::compiler::unwind {
struct LandingPlan {
    std::map<Word,Word> owner;
    std::set<Word> catchers;
    template<class Module>
    LandingPlan(const Module& image,Word base,const std::map<Word,Word>& slots,const NxEh& eh) {
        std::map<Word,std::string_view> names;
        if(!eh.sites) return;
        for(const auto& sym:image.syms)
            if(sym.shndx && !sym.name.empty()) names.try_emplace(sym.value,sym.name);
        const Word limit=image.h.size[0];
        auto call=[&](Word pc)->std::optional<Word> {
            if(pc>=limit || limit-pc<4 || (pc&3)) return {};
            auto w=image.u32(pc);
            if((w&0xfc000000)!=0x94000000) return {};
            Word dest=pc+Word(nx::signed_field(w,26))*4;
            if(dest>=limit) return {};
            return dest;
        };
        auto symbol=[&](Word address)->std::string_view {
            if(auto id=native_stub(image,slots,base,address,limit)) return image.syms[*id].name;
            auto it=names.find(address);
            return it==names.end()?std::string_view{}:it->second;
        };
        auto terminal=[&](Word pc) {
            auto helper=call(pc);
            if(!helper) helper=call(pc+4);
            if(!helper) return false;
            unsigned found=0;
            for(unsigned k=0;k<6;k++) {
                auto dest=call(*helper+4*k);
                if(!dest) continue;
                if(symbol(*dest)!=(found?"_ZSt9terminatev":"__cxa_begin_catch")) return false;
                if(++found==2) return true;
            }
            return false;
        };
        for(int i=0;i<eh.nfdes;i++) {
            const auto& frame=eh.fdes[i];
            for(unsigned j=0;j<frame.site_count;j++) {
                const auto& site=eh.sites[frame.site_first+j];
                if(!site.pad) continue;
                auto [it,added]=owner.try_emplace(site.pad,frame.start);
                check(added || it->second==frame.start,"overlapping landing pads");
                if(site.action && eh.actions[site.action-1].filter>0 && !terminal(site.pad-base))
                    catchers.insert(frame.start);
            }
        }
    }
};
}
