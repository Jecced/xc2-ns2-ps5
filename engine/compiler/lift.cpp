// SPDX-License-Identifier: GPL-3.0-or-later
// 固定 ps5-v0.2.1，仅复用通用 AArch64 发现和翻译，禁用原作的补丁、布局和符号列表。
#include "lift.hpp"
#include "clang.hpp"
#include "module_bind.hpp"
#include "extra_ops.hpp"
#include "nx_integer.hpp"
#include "nx_decode.hpp"
#include "nx_tail.hpp"
#include "nx_jump.hpp"
#include "nx_landing.hpp"
#include "nx_resume.hpp"
#include "nx_captions.hpp"
#include "nx_registry.hpp"
#include "xc_emitter.hpp"
#include "ranges.hpp"
#include <memory>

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
xc::compiler::Coverage xc::compiler::native_units(unsigned index,const Bytes& nso,Sink sink,void* context,
                                                 const NativeSites& sites,std::string* registration) {
    if(registration) registration->clear();
    if(!boot::compatible(index,nso) || nso.size()>128*1024*1024)
        throw std::invalid_argument("invalid module");
    const uint64_t base=boot::profiles[index].base;
    Nso image(nso);
    if(index==0) {
        if(image.h.off[0] || image.h.size[0]!=12516928 || image.image.size()<12516928 || sites.assist.size()!=6)
            throw std::runtime_error("invalid assist profile");
        for(const auto& [pos,hash]:sites.assist) {
            if(pos<16 || pos>12516928-20 || (pos&3) || !sites.before.contains(base+pos) ||
               source_digest(std::span(image.image).subspan(pos-16,36))!=hash)
                throw std::runtime_error("assist site mismatch");
        }
    } else if(!sites.assist.empty()) throw std::runtime_error("unexpected assist sites");
    std::set<U> emittedAssist;
    size_t captionCount=0;
    std::set<U> discovered;
    auto rows=boundaries(image,index,&discovered);
    Coverage result;
    std::unique_ptr<nx::JumpReader> tables;
    std::optional<std::map<U,U>> relative;
    auto pointer=[&](U off) {
        if(!relative) {
            relative.emplace();
            for(const auto& reloc:image.relocs) if(reloc.type==1027)
                relative->emplace(reloc.off,base+reloc.add);
        }
        auto it=relative->find(off);
        return it==relative->end()?image.u64(off):it->second;
    };
    const auto slots=unwind::native_slots(image,base);
    const unwind::ExceptionTable exceptions(image,base);
    const unwind::LandingPlan landing(image,base,slots,exceptions.view());
    result.functions=rows.size();
    std::vector<std::string> statements;
    std::set<U> labels,calls;
    std::string body;
    for(auto [start,end]:rows) {
        result.missing.push_back(base+start);
        if(end<=start || end>image.h.size[0] || ((start|end)&3))
            throw std::runtime_error("invalid native extent");
        const auto name="f_"+nx::hex_digits(base+start);
        if(auto id=unwind::native_stub(image,slots,base,start,end)) {
            const auto& sym=image.syms[*id];
            std::string action;
            body.clear();
            if(sym.shndx) {
                if(sym.value==start || !rows.count(sym.value)) {++result.unresolved;continue;}
                auto target="f_"+nx::hex_digits(base+sym.value);
                body="extern \"C\" void "+target+"(Ctx*);\n";
                action=target+"(c);";
            } else {
                action="host_import(c, "+std::to_string((U(index)<<20)|*id)+");";
            }
            body+="extern \"C\" void "+name+"(Ctx *__restrict c) { "+action+" }\n";
            if(sink) sink(context,name,body);
            ++result.candidates;
            ++result.stubs;
            result.missing.pop_back();
            continue;
        }
        statements.clear();
        labels.clear();
        calls.clear();
        bool bad=false,dispatch=false,terminates=false,extraAuth=false,storeTag=false,metadata=false;
        // 先检查结尾，常见的未实现结尾不应为整段分配字符串。
        nx::Flow tail{base+start,base+end};
        auto last=nx::decode(image.u32(end-4),base+end-4,tail);
        if(last.empty()) {++result.unknown;continue;}
        for(U pc=start;pc<end;pc+=4) {
            nx::Flow flow{base+start,base+end};
            if(pc==end-4) {
                flow=tail;
                statements.push_back(std::move(last));
            } else {
                auto text=nx::decode(image.u32(pc),base+pc,flow);
                if(text.empty()) {bad=true;break;}
                statements.push_back(std::move(text));
            }
            if(flow.jumps) labels.insert(flow.label);
            if(flow.calls) calls.insert(flow.call);
            extraAuth|=flow.extraAuth;
            storeTag|=flow.storeTag;
            metadata|=flow.metadata;
            dispatch|=flow.dispatch;
            terminates=flow.terminates;
        }
        if(bad) {++result.unknown;continue;}
        bool localDispatch=false;
        if(dispatch) {
            bool resolved=true;
            for(U pos=start;pos<end;pos+=4) {
                const auto op=image.u32(pos);
                if((op&0xfffffc1f)!=0xd61f0000) continue;
                const unsigned reg=(op>>5)&31;
                // 后发现的入口可能与已有代码重叠。沿用 nxrecomp 的运行时分派，
                // 不把原函数内的一次间接跳转推断成新入口的尾调用。
                if(discovered.count(start)) {
                    if(reg>=31 || statements.size()>16384) {resolved=false;break;}
                    localDispatch=true;
                    continue;
                }
                if(nx::tail_call(start,pos,reg,[&](U p){return image.u32(p);},[&](U p){
                    return labels.count(base+p) || sites.before.count(base+p) || sites.middle.count(base+p);
                })) {
                    statements[(pos-start)/4]="{ call_indirect(c, "+nx::reg(reg)+"); return; }";
                    continue;
                }
                if(!tables) tables=std::make_unique<nx::JumpReader>(image.image,base);
                if(tables->loaded_tail(base+start,base+end,base+pos,reg,pointer)) {
                    statements[(pos-start)/4]="{ call_indirect(c, "+nx::reg(reg)+"); return; }";
                    continue;
                }
                auto unique=tables->targets(base+start,base+end,base+pos,reg);
                if(unique.empty()) {
                    auto inside=[&](const auto& points) {
                        auto it=points.lower_bound(base+start);
                        return it!=points.end() && *it<base+end;
                    };
                    const auto pad=landing.owner.lower_bound(base+start);
                    if((pad==landing.owner.end() || pad->first>=base+end) &&
                       !inside(sites.before) && !inside(sites.middle) &&
                       tables->argument_tail(base+start,base+end,base+pos,reg)) {
                        statements[(pos-start)/4]="{ call_indirect(c, "+nx::reg(reg)+"); return; }";
                        continue;
                    }
                    // 未能静态推断目标时，保留普通 BR 的运行时地址和当前函数内每个合法指令标签。
                    if(reg>=31 || statements.size()>16384) {resolved=false;break;}
                    localDispatch=true;
                    continue;
                }
                const auto value=nx::reg(reg);
                auto branch="switch ("+value+") { ";
                for(auto addr:unique) {
                    if(addr<base+start || addr>=base+end || (addr&3)) {resolved=false;break;}
                    labels.insert(addr);
                    branch+="case "+nx::literal(addr)+": goto L_"+nx::hex_digits(addr)+"; ";
                }
                if(!resolved) break;
                statements[(pos-start)/4]=branch+"default: call_indirect(c, "+value+"); return; }";
            }
            if(!resolved) {++result.dispatch;continue;}
        }
        bool guard=false;
        if(!terminates) {
            if(rows.count(end)) calls.insert(base+end);
            else if(nx::guarded_call(image.u32(end-4)) || (image.u32(end-4)>>16)==0 ||
                    nx::rtld_hook_tail(index,start,end,image.u32(end-4),sites.entry.contains(base+start)))
                guard=true;
            else {++result.fallthrough;continue;}
        }
        for(auto target:calls) if(target<base || !rows.count(target-base)) bad=true;
        if(bad) {++result.unresolved;continue;}
        body.clear();
        if(extraAuth) body+=nx::authDeclarations;
        if(storeTag) body+="extern \"C\" void xc_stg(uint64_t);\n";
        if(metadata) body+="extern \"C\" uint64_t xc_metadata_pc(uint64_t);\n";
        if(index==0) captionCount+=attach_captions(sites,start,statements,body);
        for(auto target:calls) body+="extern \"C\" void f_"+nx::hex_digits(target)+"(Ctx*);\n";
        // 仅限已校验的 3.0.1 主模块。交换本帧可见列表前先确认根节点；
        // 递归时从同一次受保护的快照读取两个范围，不能先检查后再解引用原节点。
        const bool sceneUpdate=index==0 && start==0x7eebc0;
        const bool sceneWalk=index==0 && start==0x7eede0;
        if(sceneUpdate || sceneWalk)
            body+="extern \"C\" int xc_scene_probe(uint64_t,uint64_t,uint32_t*);\n";
        if(sceneWalk) {
            if(end!=0x7eeef0 || statements.size()!=(end-start)/4)
                throw std::runtime_error("unexpected scene walk extent");
            auto field=[&](unsigned pos,unsigned reg,const char* value) {
                auto& text=statements.at((pos-start)/4);
                text="if (captured==1) c->x["+std::to_string(reg)+"]="+value+"; else { "+text+" }";
            };
            field(0x7eedf8,22,"node[2]>>16");
            field(0x7eee10,9,"node[1]");
            field(0x7eee38,22,"node[2]&0xffffu");
            field(0x7eee44,9,"node[0]");
        }
        U pc=base+start;
        nx::ResumeBody resume(pc,base+end,landing.owner,landing.catchers.count(pc),labels);
        body+="extern \"C\" ";
        if(sites.entry.count(pc) || sites.middle.count(pc) || sites.noinline.count(pc))
            body+="__attribute__((noinline)) ";
        body+=resume.declaration+"  c->fn = "+nx::literal(pc)+";\n";
        if(sites.entry.count(pc)) body+="  if (nx_hook_entry(c, "+nx::literal(pc)+")) return;\n";
        if(localDispatch) body+="  uint64_t jt = 0;\n  const uint64_t lr0 = c->x[30];\n";
        if(sceneUpdate) body+="  if (!xc_scene_probe(c->x[0],0,nullptr)) return;\n";
        if(sceneWalk) body+="  uint32_t node[3]; const int captured=xc_scene_probe(c->x[0],c->x[1],node); if (!captured) return;\n";
        body+=resume.dispatch;
        for(auto& text:statements) {
            if(localDispatch || labels.count(pc)) body+="L_"+nx::hex_digits(pc)+": ";
            else body+="  ";
            // 跳转到站点也必须执行回调，因此包在标签内。
            bool before=sites.before.count(pc),middle=pc!=base+start && sites.middle.count(pc);
            if(before && sites.assist.contains(pc-base) && !emittedAssist.insert(pc-base).second)
                throw std::runtime_error("duplicate assist site");
            if(before || middle) body+="{ ";
            if(before) body+="nx_site_inline(c, "+nx::literal(pc)+"); ";
            if(middle) body+="if (nx_site_midhook(c, "+nx::literal(pc)+")) return; ";
            body+=text;
            if(before || middle) body+=" }";
            body+='\n';
            pc+=4;
        }
        if(guard) {
            body+="  guest_trap(\"fell off the end of a function\", "+nx::literal(base+end)+"); return;\n";
            ++result.guarded;
        } else if(!terminates) body+="  f_"+nx::hex_digits(base+end)+"(c); return;\n";
        else body+="  return;\n";
        if(localDispatch) {
            body+="L_dispatch: switch (jt) {\n";
            for(U target=base+start;target<base+end;target+=4)
                body+="  case "+nx::literal(target)+": goto L_"+nx::hex_digits(target)+";\n";
            body+="  default: if (jt == lr0) return; call_indirect(c, jt); return; }\n";
        }
        body+="}\n"+resume.wrapper;
        if(sink) sink(context,name,body);
        ++result.candidates;
        result.operations+=statements.size();
        result.missing.pop_back();
    }
    if(result.candidates+result.missing.size()!=result.functions)
        throw std::runtime_error("inconsistent native coverage");
    if(emittedAssist.size()!=sites.assist.size()) throw std::runtime_error("missing assist site");
    if(index==0 && (sites.captions.size()!=6 || captionCount!=12))
        throw std::runtime_error("missing caption site");
    if(registration) *registration=nx::registry(index,image.h.size[0],rows,landing.owner);
    return result;
}
