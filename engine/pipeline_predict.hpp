// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "pipeline_seed.hpp"
#include <algorithm>
#include <array>
#include <map>
#include <set>
#include <span>
#include <tuple>
#include <vector>

namespace xc::ps5::predict {
using seed::Recipe;
using seed::State;
using Program=std::array<uint64_t,3>;
// 每个位置用四位记录浮点、无符号、有符号及向量宽度。未知接口一律跳过。
struct Interface {
    uint64_t types{};
    bool valid{};
};
inline Interface inspect(std::span<const uint32_t> words,bool vertex) {
    if(words.size()<5 || words[0]!=0x07230203) return {};
    struct Var { unsigned id,type; };
    std::map<unsigned,unsigned> types,pointers,locations;
    std::vector<Var> vars;
    bool entry=false;
    for(size_t at=5;at<words.size();) {
        const auto* w=words.data()+at;
        const unsigned n=w[0]>>16,op=w[0]&65535;
        if(!n || n>words.size()-at) return {};
        if(op==15 && n>=4 && w[1]==(vertex?0u:4u)) entry=true;
        if(op==71 && n==4 && w[2]==30) locations[w[1]]=w[3];
        if(op==22 && n==3 && w[2]==32) types[w[1]]=1;
        if(op==21 && n==4 && w[2]==32 && w[3]<2) types[w[1]]=5+4*w[3];
        if(op==23 && n==4 && w[3]>=2 && w[3]<=4 && types.count(w[2]))
            types[w[1]]=types[w[2]]+w[3]-1;
        if(op==32 && n==4) pointers[w[1]]=w[3];
        if(op==59 && n>=4 && w[3]==(vertex?1u:3u)) vars.push_back({w[2],w[1]});
        if(op==54) break;
        at+=n;
    }
    Interface out{0,entry};
    for(auto var:vars) {
        if(!locations.count(var.id)) continue;
        const auto loc=locations[var.id],type=types[pointers[var.type]];
        if(!type || loc>=(vertex?16u:8u) || ((out.types>>(4*loc))&15)) return {};
        out.types|=uint64_t(type)<<(4*loc);
    }
    return out;
}

// 从实测的输入和输出联合分布选择状态。相同着色器优先，不做格式笛卡尔积。
struct Model {
    using Pair=std::array<uint64_t,2>;
    using Counts=std::map<uint32_t,unsigned>;
    std::map<Pair,Counts> layout;
    std::map<uint64_t,Counts> vertex,fragment;
    std::set<Program> seen;
    void learn(const Recipe& r,Interface vs,Interface fs) {
        const auto& s=seed::states[r.state];
        seen.insert({r.stages[0],r.stages[1],r.stages[2]});
        if(r.samplers || r.stages[2] || !r.stages[1] || !vs.valid || !fs.valid ||
           s.raster[7] || s.raster[8] || s.raster[9] || s.raster[10] || s.raster[12]) return;
        ++layout[{vs.types,fs.types}][r.state];
        ++vertex[r.stages[0]][r.state];
        ++fragment[r.stages[1]][r.state];
    }
    static unsigned votes(const std::map<uint64_t,Counts>& table,uint64_t id,unsigned state) {
        auto it=table.find(id);
        if(it==table.end()) return 0;
        auto found=it->second.find(state);
        return found==it->second.end()?0:found->second;
    }
    std::vector<unsigned> rank(Program prog,Interface vs,Interface fs) const {
        if(!prog[0] || !prog[1] || prog[2] || !vs.valid || !fs.valid || seen.count(prog)) return {};
        auto it=layout.find({vs.types,fs.types});
        if(it==layout.end()) return {};
        std::vector<unsigned> out;
        for(auto [key,n]:it->second) if(n) out.push_back(key);
        auto score=[&](unsigned k) {
            return std::tuple{votes(fragment,prog[1],k),votes(vertex,prog[0],k),it->second.at(k)};
        };
        std::stable_sort(out.begin(),out.end(),[&](unsigned a,unsigned b){return score(a)>score(b);});
        return out;
    }
    // 只复用实际同时出现过的一整组属性、附件、深度和混合参数。
    // 第二、第三项还必须得到相同着色器的佐证。避免无关材质间的交叉展开。
    std::vector<unsigned> variants(Program prog,Interface vs,Interface fs) const {
        auto choices=rank(prog,vs,fs);
        std::vector<unsigned> out;
        for(auto id:choices) {
            const auto& s=seed::states[id];
            if(s.samples!=1 || s.count>8 || s.attributes>16 || s.raster[2]>10) continue;
            bool ok=true;
            unsigned locations=0;
            for(unsigned i=0;i<s.attributes;++i) {
                const auto& a=s.attr[i];
                if(a.location>=16 || a.binding>=16 || !a.format || (locations&(1u<<a.location))) {ok=false;break;}
                locations|=1u<<a.location;
            }
            for(unsigned i=0;i<16;++i)
                if(((vs.types>>(4*i))&15) && !(locations&(1u<<i))) ok=false;
            if(!ok || (!s.count && !s.depth && !s.stencil)) continue;
            if(!out.empty() && !votes(fragment,prog[1],id) && !votes(vertex,prog[0],id)) continue;
            out.push_back(id);
            if(out.size()==3) break;
        }
        return out;
    }
};
}
