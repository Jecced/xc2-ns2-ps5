// SPDX-License-Identifier: GPL-3.0-or-later
// 从已挂载的原包逐个取得模块，同一份映像同时生成函数和登记表。输出仍需最终链接和登记。
#pragma once
#include "nx_partition.hpp"
#include "nx_layout_cache.hpp"
#include "module_bind.hpp"
#include "package.hpp"
#include "xc_sites.hpp"
#include <charconv>
namespace xc::compiler {
struct ArchiveStats {
    std::array<Coverage,std::size(boot::profiles)> modules{};
    size_t entries=0,converted=0,operations=0,units=0,hits=0,bytes=0,tables=0,reusedTables=0,tableBytes=0;
    bool complete() const {
        if(entries!=110631 || entries!=converted || !units || tables!=modules.size()) return false;
        size_t count=0;
        for(const auto& m:modules) {
            if(!m.functions || m.functions!=m.candidates || m.unknown || m.unresolved || m.dispatch || m.fallthrough)
                return false;
            count+=m.functions;
        }
        return count==entries;
    }
};

inline void archive_function(void* state,const std::string& name,const std::string& source) {
    if(!name.starts_with("f_")) throw std::runtime_error("unexpected native symbol");
    uint64_t address=0;
    const auto* stop=name.data()+name.size();
    auto [end,error]=std::from_chars(name.data()+2,stop,address,16);
    if(error!=std::errc{} || end!=stop) throw std::runtime_error("invalid native address");
    static_cast<NativePartition*>(state)->append(address,source);
}

inline ArchiveStats compile_archive(const std::string& directory,const std::string& header,unsigned workers,
        NativeProducts* output=nullptr,const std::array<std::vector<uint8_t>,std::size(boot::profiles)>* inputs=nullptr) {
    if(!pack::active() || header.empty() || directory.empty()) throw std::invalid_argument("missing compiler input");
    NativeJobs jobs(directory,header,workers,output);
    const auto path=directory+"/cpu-layout-v1.cache";
    const auto& id=pack::catalog().archive_id;
    ShardLayout layout;
    // 正式版固定分片边界，不允许外部布局清单影响整套校验。
    const bool reuse=!output && LayoutCache::load(path,id,layout);
    NativePartition parts(jobs,4u<<20,reuse?&layout:nullptr);
    ArchiveStats stats;
    std::array<std::string,std::size(boot::profiles)> tables;
    for(unsigned i=0;i<tables.size();++i) {
        std::vector<uint8_t> module;
        if(output) output->check();
        if(!inputs && !pack::module(boot::profiles[i].name,module)) throw std::runtime_error("missing archive module");
        auto& m=stats.modules[i];
        m=native_units(i,inputs?(*inputs)[i]:module,archive_function,&parts,embedded_sites(i),&tables[i]);
        stats.entries+=m.functions;
        stats.converted+=m.candidates;
        stats.operations+=m.operations;
    }
    parts.finish();
    stats.units=jobs.units;
    stats.hits=jobs.hits;
    stats.bytes=jobs.bytes;
    // 登记表不与大分片同时编译，限制峰值。即使缺函数也保留引用，供链接检查报告缺口。
    for(unsigned i=0;i<tables.size();++i) {
        std::vector<char> object;
        bool hit=false;
        std::string error;
        if(output) output->check();
        auto file=directory+"/"+boot::profiles[i].name+(output?".nxobj":".trial");
        if(tables[i].empty() || !(output && output->fresh ?
             fresh_cpp20(file,header+"\n"+tables[i],object,error) :
             cached_cpp20(file,header+"\n"+tables[i],object,error,hit)))
            throw std::runtime_error("registry compilation: "+error.substr(0,320));
        stats.tableBytes+=object.size();
        stats.reusedTables+=hit;
        if(output) output->append(std::move(object));
        ++stats.tables;
    }
    if(!reuse && !output) {
        layout.ends=std::move(parts.ends);
        for(const auto& m:stats.modules)
            layout.missing.insert(layout.missing.end(),m.missing.begin(),m.missing.end());
        if(!LayoutCache::save(path,id,std::move(layout))) throw std::runtime_error("layout save failed");
    }
    return stats;
}
}
