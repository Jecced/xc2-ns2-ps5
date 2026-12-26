// SPDX-License-Identifier: GPL-3.0-or-later
// 对照 nxrecomp/funcs.py 的函数边界规则。仅处理已验证的 NSO，相对地址由调用方统一加基址。
#pragma once
namespace xc::compiler {
using Ranges=std::map<uint64_t,uint64_t>;
static Ranges boundaries(const Nso& n,unsigned index,std::set<U>* discovered=nullptr) {
    const U lo=n.h.off[0],hi=lo+n.h.size[0];
    require(!lo && hi>=8 && hi<=n.image.size() && hi%4==0,"bad text");
    auto in=[&](U x){return x<hi && x%4==0;};
    auto word=[&](U x){return n.u32(x);};
    Ranges exact,rows;
    for(auto [a,b]:n.extents(n.unwind_table()))
        if(in(a) && b>a && b<=hi && b%4==0) exact[a]=b;
    for(auto& sym:n.syms)
        if(sym.shndx && (sym.info&15)==2 && in(sym.value) && sym.size && sym.size%4==0 && sym.size<=hi-sym.value)
            exact.try_emplace(sym.value,sym.value+sym.size);
    auto containing=[&](U x){
        auto it=exact.upper_bound(x);
        if(it==exact.begin()) return exact.end();
        --it;
        return x<it->second?it:exact.end();
    };
    const bool entry=(word(0)&0xfc000000)==0x14000000;
    const U header=U(word(4))+28;
    std::set<U> starts;
    for(auto [a,b]:exact) starts.insert(a);
    auto add=[&](U a){
        if(in(a) && (entry || a>=header) && containing(a)==exact.end()) starts.insert(a);
    };
    for(auto& rel:n.relocs) if(rel.type==1027) add(rel.add);
    for(U pc=lo;pc<hi;pc+=4) {
        const auto w=word(pc);
        if((w&0x7c000000)!=0x14000000) continue;
        const U t=pc+U(lift_imm::sext(w&0x3ffffff,26)*4);
        if((w>>31) || containing(pc)!=exact.end()) add(t);
    }
    U last=lo;
    auto gap=[&](U end){
        U a=std::max(header,last);
        require(a%4==0,"unaligned MOD0");
        while(a<end) {
            U b=a;
            while(b<end) {
                auto w=word(b);
                b+=4;
                if((w&0xfffffc1f)==0xd65f0000 || (w&0xfffffc1f)==0xd61f0000 ||
                   (w&0xfc000000)==0x14000000) break;
            }
            while(a<b && (!word(a) || word(a)==0xd503201f)) a+=4;
            if(a<b) rows[a]=b;
            a=b;
        }
    };
    for(auto it=starts.begin();it!=starts.end();++it) {
        U a=*it;
        gap(a);
        U b=exact.count(a)?exact.at(a):(std::next(it)==starts.end()?hi:*std::next(it));
        if(entry && a==0) b=4;
        rows[a]=b;
        last=std::max(last,b);
    }
    gap(hi);
    if(entry) rows[0]=4;
    // nxrecomp 的 3.0.1 配置在 rtld 内另列了一个入口。
    if(index==3 && in(0x1470)) rows.try_emplace(0x1470,0x1474);
    // 3.0.1 sites-main.txt 的六个函数中段回调，保留原函数的范围。
    if(index==0) for(U a:{0x75680c,0x756824,0x7571fc,0x6fa790,0x7802e4,0x028eb8}) {
        require(in(a),"invalid midhook");
        auto next=rows.upper_bound(a);
        rows.try_emplace(a,next==rows.end()?hi:next->first);
    }
    // 直接跳转会暴露未列入符号表的导入存根。函数内部跳转不能分裂函数。
    std::set<U> new_starts;
    for(auto [a,b]:rows) {
        for(U pc=a;pc<b;pc+=4) {
            const auto w=word(pc);
            U target;
            if((w&0x7c000000)==0x14000000)
                target=pc+U(lift_imm::sext(w&0x3ffffff,26)*4);
            else if((w&0xff000010)==0x54000000 || (w&0x7e000000)==0x34000000)
                target=pc+U(lift_imm::sext((w>>5)&0x7ffff,19)*4);
            else if((w&0x7e000000)==0x36000000)
                target=pc+U(lift_imm::sext((w>>5)&0x3fff,14)*4);
            else continue;
            if(in(target) && (target<a || target>=b || (w&0xfc000000)==0x94000000) && !rows.count(target))
                new_starts.insert(target);
        }
    }
    for(auto it=new_starts.rbegin();it!=new_starts.rend();++it) {
        const auto next=rows.upper_bound(*it);
        rows[*it]=next==rows.end()?hi:next->first;
    }
    if(discovered) *discovered=std::move(new_starts);
    return rows;
}
}
