// SPDX-License-Identifier: GPL-3.0-or-later
// 动态模块走引擎现有的 ModEntry 接口。表及代码映像都须存活至引擎完全退出。
#pragma once
#include "nx_module.hpp"
#include "nx_restore.hpp"
#include "xc2_modules.h"
#include <memory>
extern "C" int xc2_rt_main(int,char**);
extern "C" const char* xc2_rt_build_stamp();
namespace xc::compiler::nx {
class EngineModules {
    static constexpr unsigned order[]={3,0,2,4,5,6,1};
    static_assert(std::size(order)==std::size(boot::profiles));
    std::array<std::unique_ptr<BoundModule>,std::size(order)> modules;
    std::array<ModEntry,std::size(order)> entries{};
    bool started=false,published=false;
public:
    EngineModules()=default;
    EngineModules(const EngineModules&)=delete;
    EngineModules& operator=(const EngineModules&)=delete;
    ~EngineModules() {clear();}
    void clear() {
        if(published) xc2_rt_set_modules(nullptr,0);
        published=false;
    }
    void add(std::unique_ptr<BoundModule> image) {
        if(!image || started) throw std::logic_error("invalid module registration");
        const auto i=image->view().index;
        if(i>=modules.size() || modules[i]) throw std::logic_error("duplicate module index");
        modules[i]=std::move(image);
    }
    const unwind::Cfi& cfi(unsigned i) const & {
        if(i>=modules.size() || !modules[i]) throw std::logic_error("missing module unwind data");
        return modules[i]->cfi();
    }
    int publish(const char* stamp) & {
        if(started || !stamp || !*stamp || !std::strcmp(stamp,"unknown")) return 2;
        const char* runtime=xc2_rt_build_stamp();
        if(!runtime || std::strcmp(stamp,runtime)) return 3;
        size_t functions=0,pads=0,symbols=0;
        for(unsigned n=0;n<entries.size();++n) {
            const auto i=order[n];
            if(!modules[i] || !unwind::restorable(modules[i]->cfi())) return 2;
            const auto& m=modules[i]->view();
            if(m.index!=i || m.nfns<1 || !m.fns || m.nsyms<1 || !m.syms ||
               m.nresume<0 || (m.nresume && !m.resume)) return 2;
            functions+=m.nfns;
            pads+=m.nresume;
            symbols+=m.nsyms;
            entries[n]={m.name,&m,&registryAbi};
        }
        if(functions!=110631 || pads!=1967 || symbols!=32679) return 2;
        started=true;
        xc2_rt_set_modules(entries.data(),int(entries.size()));
        published=true;
        return 0;
    }
    int run(int argc,char** argv,const char* stamp) & {
        if(argc<=0 || !argv) return 2;
        if(int rc=publish(stamp)) return rc;
        struct Reset {EngineModules& self;~Reset(){self.clear();}} reset{*this};
        return xc2_rt_main(argc,argv);
    }
};
}
