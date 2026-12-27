// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "part_workers.hpp"
#include "vertex_variants.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <charconv>
#include <cstdint>
#include <fstream>
#include <set>
#include <string>
#include <thread>
#include <unordered_set>
#include <vector>

namespace xc::ps5::full {
// 只对 3.0.1 已校验的清单生效。组合以外还存在独立的顶点和计算程序。
constexpr unsigned groups=10877, modules=12137, singles=60, jobs=groups+singles;
// 独立着色器的中间代码远大于常规组合。分段释放，后续仍按原来的边界去重。
constexpr unsigned batch_end(unsigned base) {
    return base<singles ? std::min(base+12,singles) : std::min(jobs,(base/128+1)*128);
}
struct Work {
    std::atomic<bool> cancel{},finished{},compiling{},supplement{};
    std::atomic<unsigned> done{},resumed{},pred_total{},pred_done{},pred_failed{};
    std::atomic<bool> predicting{};
    void (*trim)()=nullptr;
};
// 独立程序限制为两路，普通图形组合继续四路。分阶段加权，保留真实完成数。
constexpr double fraction(unsigned done,bool supplement=false) {
    if(supplement) return double(std::min(done,jobs))/jobs;
    return done<=singles ? .8*done/singles : .8+.2*double(std::min(done,jobs)-singles)/groups;
}
struct Program {
    uint64_t vs,fs,gs;
};
inline bool plan(std::istream& table,std::vector<Program>& programs,
                 unsigned pairs=groups,unsigned count=modules,unsigned extra=singles) {
    std::string line;
    if(programs.size()!=pairs || !std::getline(table,line) || line!="hash\tresources") return false;
    std::unordered_set<uint64_t> all,used;
    while(std::getline(table,line)) {
        uint64_t id{};
        if(line.size()<17 || line[16]!='\t' || all.size()>=count) return false;
        auto r=std::from_chars(line.data(),line.data()+16,id,16);
        if(r.ec!=std::errc{} || r.ptr!=line.data()+16 || !id || !all.insert(id).second) return false;
    }
    if(!table.eof() || table.bad() || all.size()!=count) return false;
    std::set<std::array<uint64_t,3>> checked;
    for(auto g:programs) {
        if(!g.vs || !g.fs || !checked.insert({g.vs,g.fs,g.gs}).second) return false;
        for(auto id:{g.vs,g.fs,g.gs}) if(id) {
            if(!all.count(id)) return false;
            used.insert(id);
        }
    }
    if(used.size()+extra!=count) return false;
    for(auto id:all) if(!used.count(id)) programs.push_back({id,0,0});
    std::sort(programs.begin(),programs.end(),[](auto a,auto b){
        return std::array{a.fs,a.vs,a.gs}<std::array{b.fs,b.vs,b.gs};
    });
    return true;
}
inline bool read(const std::string& dir,std::vector<Program>& out) {
    std::ifstream src(dir+"/programs.bin",std::ios::binary),table(dir+"/spirv/results.tsv");
    char tag[8];
    uint32_t n=0,pad=0;
    if(!src.read(tag,8) || std::string(tag,8)!="MPRPRG01" ||
       !src.read(reinterpret_cast<char*>(&n),4) || n!=groups ||
       !src.read(reinterpret_cast<char*>(&pad),4) || pad) return false;
    static_assert(sizeof(Program)==24);
    out.resize(n);
    return src.read(reinterpret_cast<char*>(out.data()),n*sizeof(Program)) &&
           src.peek()==std::char_traits<char>::eof() && !src.bad() && plan(table,out);
}
// 绑定已验证归档的清单、驱动缓存用途和本端编译策略。驱动及 UUID 另由 PipelineKey 校验。
inline uint64_t schema(std::istream& source,const std::string& policy) {
    unsigned char manifest[168];
    if(!source.read(reinterpret_cast<char*>(manifest),sizeof manifest) ||
       source.peek()!=std::char_traits<char>::eof() || source.bad()) return 0;
    uint64_t value=0x5843324700000001ull;
    for(auto b:manifest) value=(value^b)*1099511628211ull;
    for(unsigned char b:policy) value=(value^b)*1099511628211ull;
    return value;
}
// 仅沿用清单、驱动、设备和旧策略都匹配的部件库。无效清单保持无效。
constexpr uint64_t variant_schema(uint64_t previous) {
    return previous ? previous^0x5843325f56415231ull : 0;
}
}
namespace nxrt::nvn::be::gpu {
void xc_prepare_all(xc::ps5::full::Work&);
void xc_prepare_predictions(xc::ps5::full::Work&);
}
