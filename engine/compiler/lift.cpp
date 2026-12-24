// SPDX-License-Identifier: GPL-3.0-or-later
// 固定 ps5-v0.2.1，仅复用通用 AArch64 发现和翻译，禁用原作的补丁、布局和符号列表。
#include "lift.hpp"
#include "module_bind.hpp"
#include "xc_emitter.hpp"
#include "ranges.hpp"

std::map<uint64_t,std::string> make_patches(const PatchContext&) { return {}; }
std::string apply_patch(const PatchContext&,const std::string&,uint64_t) {
    throw std::logic_error("unexpected patch");
}
xc::compiler::Report xc::compiler::lift(unsigned index,const Bytes& nso,Sink sink,void* context) {
    if(!boot::compatible(index,nso) || nso.size()>128*1024*1024)
        throw std::invalid_argument("invalid module");
    const auto& spec=boot::profiles[index];
    Nso image(nso);
    auto rows=boundaries(image,index);
    Discovery discovery(image,spec.base);
    const std::string empty;
    const std::map<std::string,U> sites;
    Emitter emitter(discovery,empty,sites,&empty);
    Report r;
    std::set<U> refs;
    std::string code;
    auto flush=[&] {
        if(code.empty()) return;
        std::string unit;
        for(auto addr:refs) unit+="void "+fn(addr)+"(Cpu *c);\n";
        if(sink) sink(context,std::string(spec.name)+"_"+std::to_string(r.units),unit+code);
        ++r.units;
        code.clear();
        refs.clear();
    };
    for(auto [start,finish]:rows) {
        const auto a=spec.base+start,b=spec.base+finish;
        auto scan=discovery.scan(a,b);
        auto lines=emitter.function(a,b,scan,refs);
        for(auto& line:lines) {
            if(line.find("rt_udf(")!=line.npos) ++r.traps;
            code+=line;
            code+='\n';
        }
        ++r.functions;
        if(code.size()>=1024*1024 || r.functions%1024==0) flush();
    }
    flush();
    if(!r.functions || !r.units) throw std::runtime_error("empty module");
    return r;
}
std::vector<uint64_t> xc::compiler::entries(unsigned index,const Bytes& nso) {
    if(!boot::compatible(index,nso)) throw std::invalid_argument("invalid module");
    auto rows=boundaries(Nso(nso),index);
    std::vector<uint64_t> addresses;
    for(auto [a,b]:rows) addresses.push_back(boot::profiles[index].base+a);
    return addresses;
}
