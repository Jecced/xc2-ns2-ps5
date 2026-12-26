// SPDX-License-Identifier: GPL-3.0-or-later
#define S9_PARSER_ONLY
#include "dump.cpp"
#include "lift_imm.h"
#include "ranges.hpp"
#include "nx_landing.hpp"
#include "nx_module.hpp"
#include <cassert>
#include <memory>
#ifdef XC_ENGINE_BIND
#include "nx_engine.hpp"
static xc::compiler::nx::EngineModules group;
static char title[]="test";
static char* args[]={title,nullptr};
#ifndef __PROSPERO__
static const ModEntry* registered=nullptr;
static int launches=0;
extern "C" const char* xc2_rt_build_stamp() {return "test-host";}
extern "C" void xc2_rt_set_modules(const ModEntry* ptr,int count) {
    assert((!ptr && count==0 && registered) || (ptr && count==7 && !registered));
    registered=ptr;
}
extern "C" int xc2_rt_main(int argc,char** argv) {
    assert(argc==1 && argv==args && registered);
    const char* order[]={"rtld","main","subsdk0","subsdk1","subsdk2","subsdk3","sdk"};
    for(unsigned n=0;n<7;n++) {
        auto& m=registered[n];
        assert(!std::strcmp(m.file,order[n]) && *m.abi==NXRECOMP_ABI_VERSION);
        assert(!std::strcmp(m.nx->name,order[n]) && m.nx->syms[0].name && m.nx->fns[0].fn);
        if(m.nx->eh) assert(group.cfi(m.nx->index).rows.data()==m.nx->eh->rows);
    }
    ++launches;
    return 17;
}
#endif
#endif
// 用自制函数验证绑定和持有期，不执行任何游戏代码。
static void ordinary(Ctx*) {}
static void landing(Ctx*,uint64_t) {}
static void binding(unsigned i,const Nso& image,const xc::compiler::Ranges& ranges,
                    const xc::compiler::unwind::LandingPlan& plan,const std::string& path) {
    using namespace xc::compiler::nx;
    std::vector<FnEntry> functions;
    std::vector<NxResume> pads;
    const auto base=xc::boot::profiles[i].base;
    for(auto [lo,hi]:ranges) functions.push_back({base+lo,ordinary});
    for(auto [pad,entry]:plan.owner) pads.push_back({pad,landing});
    auto address=[](const std::string& key){return key.starts_with("f_")?uintptr_t(ordinary):uintptr_t(landing);};
    LinkedTables tables{registryAbi,functions,pads};
    auto rejected=[&](LinkedTables input) {
        try {BoundModule invalid(i,image,input,address);}
        catch(const std::runtime_error&) {return;}
        throw std::logic_error("accepted damaged table");
    };
    rejected({registryAbi+1,functions,pads});
    rejected({registryAbi,tables.functions.subspan(1),pads});
    if(i==0) {
        functions[0].fn=nullptr;
        rejected(tables);
        functions[0].fn=ordinary;
        std::swap(functions[0],functions[1]);
        rejected(tables);
        std::swap(functions[0],functions[1]);
        try {
            BoundModule invalid(i,image,tables,[](const std::string&){return uintptr_t(landing);});
            throw std::logic_error("accepted foreign address");
        } catch(const std::runtime_error&) {}
    }
    if(!pads.empty()) {
        pads[0].pad++;
        rejected(tables);
        pads[0].pad--;
    }
    auto bound=std::make_unique<BoundModule>(i,image,tables,address);
    functions.clear();
    pads.clear();
    const auto& module=bound->view();
    assert(module.index==i && module.base==base && module.text_end==base+image.h.size[0]);
    assert(size_t(module.nfns)==ranges.size() && module.fns[0].fn==ordinary);
    assert(size_t(module.nresume)==plan.owner.size() && (!module.nresume || module.resume[0].fn==landing));
    assert(bound->cfi().flags.size()==bound->cfi().rows.size());
    if(module.eh) assert(module.eh->rows==bound->cfi().rows.data());
    std::ofstream out(path,std::ios::binary);
    for(int k=0;k<module.nsyms;++k) {
        const auto& sym=module.syms[k];
        out<<std::hex<<sym.value<<' '<<sym.defined<<' '<<sym.name<<'\n';
    }
    out.close();
    if(!out) throw std::runtime_error("symbol write failed");
#ifdef XC_ENGINE_BIND
    group.add(std::move(bound));
#endif
}
int main(int argc,char** argv) try {
    if(argc!=3) return 2;
    namespace eh=xc::compiler::unwind;
    using namespace xc::compiler::nx;
    const auto b=xc::boot::profiles[0].base;
    for(auto pad:{b-4,b+1,b+8}) {
        try {registry(0,12,{{0,8}},{{pad,b}});return 3;}
        catch(const std::invalid_argument&) {}
    }
    for(unsigned i=0;i<std::size(xc::boot::profiles);i++) {
#ifdef XC_ENGINE_BIND
        if(group.run(1,args,"test-host")!=2) return 7;
#endif
        auto spec=xc::boot::profiles[i];
        std::ifstream in(std::string(argv[1])+"/"+spec.name,std::ios::binary);
        Bytes bytes(std::istreambuf_iterator<char>{in},{});
        if(!xc::boot::compatible(i,bytes)) return 4;
        Nso image(bytes);
        const auto ranges=xc::compiler::boundaries(image,i);
        eh::ExceptionTable exceptions(image,spec.base);
        eh::LandingPlan plan(image,spec.base,eh::native_slots(image,spec.base),exceptions.view());
        binding(i,image,ranges,plan,std::string(argv[2])+"/"+spec.name+".symbols");
        std::ofstream out(std::string(argv[2])+"/"+spec.name+".cpp",std::ios::binary);
        out<<registry(i,image.h.size[0],ranges,plan.owner);
        out.close();
        if(!out) return 5;
    }
#ifdef XC_ENGINE_BIND
    if(group.run(1,args,"unknown")!=2 || group.run(1,args,"wrong")!=3 ||
       group.run(1,args,"test-host")!=17 || group.run(1,args,"test-host")!=2) return 8;
#ifndef __PROSPERO__
    assert(launches==1 && !registered);
#endif
#endif
} catch(const std::exception& e) {
    std::cerr<<e.what()<<"\n";
    return 6;
}
