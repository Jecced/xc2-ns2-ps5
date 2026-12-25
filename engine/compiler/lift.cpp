// SPDX-License-Identifier: GPL-3.0-or-later
// 固定 ps5-v0.2.1，仅复用通用 AArch64 发现和翻译，禁用原作的补丁、布局和符号列表。
#include "lift.hpp"
#include "module_bind.hpp"
#include "extra_ops.hpp"
#include "nx_integer.hpp"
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
        std::set<U> local;
        auto lines=emitter.function(a,b,scan,local);
        // nxrecomp 对没有后继函数的末尾走越界处理，不能产生不存在的外部引用。
        for(U target:local) {
            if(rows.count(target-spec.base)) {refs.insert(target); continue;}
            if(target!=b) throw std::runtime_error("unresolved direct branch");
            const auto jump="__attribute__((musttail)) return "+fn(target)+"(c);";
            size_t replaced=0;
            for(auto& line:lines) {
                auto pos=line.find(jump);
                if(pos==line.npos) continue;
                line.replace(pos,jump.size(),"rt_udf(c, "+hx(target)+");");
                ++replaced;
            }
            if(!replaced) throw std::runtime_error("unresolved tail");
        }
        for(auto& line:lines) {
            // 原子访问的非对齐异常受条件保护，不作为未转换指令计数。
            auto first=line.find_first_not_of(" \t");
            if(first!=line.npos && line.compare(first,7,"rt_udf(")==0) ++r.traps;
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
xc::compiler::LeafStats xc::compiler::integer_leaves(unsigned index,const Bytes& nso,Sink sink,void* context) {
    if(!boot::compatible(index,nso) || nso.size()>128*1024*1024)
        throw std::invalid_argument("invalid module");
    const uint64_t base=boot::profiles[index].base;
    Nso image(nso);
    auto rows=boundaries(image,index);
    LeafStats result;
    result.examined=rows.size();
    for(auto [start,end]:rows) {
        // 仅接受范围末尾为标准 RET X30 且至少有一条运算的候选。
        if(end<=start || end-start<8 || end>image.h.size[0] || (end|start)&3 ||
           image.u32(end-4)!=0xd65f03c0) continue;
        std::string body;
        U pc=start;
        for(;pc<end-4;pc+=4) {
            auto statement=nx::integer(image.u32(pc),base+pc);
            if(statement.empty()) break;
            body+="  "+statement+"\n";
        }
        if(pc!=end-4) continue;
        const auto address=nx::literal(base+start);
        const auto name="f_"+address.substr(2,address.size()-5);
        if(sink) sink(context,name,"extern \"C\" void "+name+"(Ctx *__restrict c) {\n  c->fn = "+
                  address+";\n"+body+"  return;\n}\n");
        ++result.accepted;
        result.operations+=(end-start)/4-1;
    }
    return result;
}
