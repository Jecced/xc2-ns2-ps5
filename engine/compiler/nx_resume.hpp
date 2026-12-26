// SPDX-License-Identifier: GPL-3.0-or-later
// 为带恢复地址的函数生成第二入口。普通调用、捕获恢复和异常清理共用函数体。
#pragma once
#include "nx_flow.hpp"
#include <map>
#include <set>
#include <stdexcept>
namespace xc::compiler::nx {
struct ResumeBody {
    string declaration,dispatch,wrapper;
    ResumeBody(uint64_t entry,uint64_t end,const std::map<uint64_t,uint64_t>& owner,
               bool catches,std::set<uint64_t>& labels) {
        const auto id=hex_digits(entry);
        auto it=owner.lower_bound(entry);
        const bool hasPads=it!=owner.end() && it->first<end;
        if(!hasPads) {
            if(catches) throw std::runtime_error("catch without landing pad");
            declaration="void f_"+id+"(Ctx *__restrict c) {\n";
            return;
        }
        declaration="void u_"+id+"(Ctx *__restrict c, uint64_t rp) {\n";
        dispatch="  if (rp) switch (rp) {\n";
        for(;it!=owner.end() && it->first<end;++it) {
            const auto pad=it->first;
            if(it->second!=entry || (pad&3)) throw std::runtime_error("landing pad owner mismatch");
            labels.insert(pad);
            dispatch+="  case "+literal(pad)+": goto L_"+hex_digits(pad)+";\n";
        }
        dispatch+="  default: guest_trap(\"resume at an address that is not a landing pad of this function\", rp); return; }\n";
        wrapper="extern \"C\" void f_"+id+"(Ctx *__restrict c) { "+
                (catches?"nx_catch_call(c, u_"+id+");":"u_"+id+"(c, 0);")+" }\n";
    }
};
}
