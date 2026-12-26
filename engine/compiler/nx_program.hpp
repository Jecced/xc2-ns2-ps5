// SPDX-License-Identifier: GPL-3.0-or-later
// 包含此文件前用与 lift.cpp 同版的 Nso 解析器和 ranges.hpp。
#pragma once
#include "nx_cache.hpp"
#include "nx_engine.hpp"
#include "nx_link.hpp"
#include <chrono>
#include <cstdio>

namespace xc::compiler::nx {
struct ProgramReport {
    size_t functions,resumes,bytes;
    unsigned hits;
    bool direct,repaired;
    double read_ms,prepare_ms,link_ms,bind_ms;
};
class Program {
    // 销毁顺序必须先解绑模块，再释放指令映像。
    std::unique_ptr<NativeImage> image;
    EngineModules modules;
public:
    bool unwind(unsigned i,const void* rows,uint32_t row,uint64_t cfa,
                const uint64_t* before,uint64_t* after) const {
        if(!image || i>=std::size(boot::profiles)) return false;
        return xc::compiler::unwind::restore(modules.cfi(i),rows,row,cfa,before,after);
    }
    ProgramReport prepare(const std::string& directory,const std::string& header,const char* stamp,
                 std::span<const GameExport> exports,GameLinkAllocator allocator,
                 std::atomic<unsigned>& progress,const std::atomic<unsigned>& stop,unsigned workers,
                 bool (*seal)(void*,NativeImage::Layout),std::atomic<bool>* inputsReady=nullptr) {
        using Clock=std::chrono::steady_clock;
        if(image || stop || !seal || !pack::active()) throw std::runtime_error("invalid program state");
        const auto start=Clock::now();
        auto raw=read_inputs(stop);
        const auto loaded=Clock::now();
        NativeCache cache;
        cache.prepare(raw,directory,header,progress,stop,workers,inputsReady);
        const auto compiled=Clock::now();
        if(stop || cache.objects.size()!=NativeCache::count) throw std::runtime_error("native build stopped");
        std::vector<std::string> names;
        std::vector<GameLinkObject> inputs;
        names.reserve(cache.objects.size());
        for(const auto& part:cache.objects) {
            names.push_back("module-"+std::to_string(names.size()));
            inputs.push_back({part.data(),part.size(),names.back().c_str()});
        }
        image=std::make_unique<NativeImage>(inputs,exports,allocator);
        cache.objects.clear();
        if(image->functions()!=110631 || image->resumes()!=742) throw std::runtime_error("native symbol count");
        // 重定位成功后才允许执行。任一保护操作失败时禁止登记模块。
        if(!seal(allocator.context,image->layout())) throw std::runtime_error("native page protection failed");
        const auto linked=Clock::now();
        progress=96;
        for(unsigned i=0;i<raw.size();++i) {
            if(stop) throw std::runtime_error("module binding cancelled");
            Nso nso(raw[i]);
            modules.add(std::make_unique<BoundModule>(i,nso,image->tables(i),
                [&](const std::string& name){return image->resolve(name);}));
            progress=96+(i+1)*3/raw.size();
        }
        if(stop || modules.publish(stamp)) throw std::runtime_error("module registration failed");
        auto millis=[](auto t){return std::chrono::duration<double,std::milli>(t).count();};
        progress=100;
        return {image->functions(),image->resumes(),image->bytes(),cache.hits,cache.direct,cache.repaired,
                millis(loaded-start),millis(compiled-loaded),millis(linked-compiled),millis(Clock::now()-linked)};
    }
};
}
