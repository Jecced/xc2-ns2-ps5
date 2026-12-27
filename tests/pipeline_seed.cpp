// SPDX-License-Identifier: GPL-3.0-or-later
#include "../engine/pipeline_seed.hpp"
#include "../engine/pipeline_boot.hpp"
#include <cassert>
#include <cstdio>
#include <unordered_map>
#include <unordered_set>
#include <vector>

using namespace xc::ps5::seed;
struct Record { uint64_t h[3],uint_samplers; uint8_t rest[280]; };
static_assert(sizeof(Record)==312);
static uint64_t digest(const Record& r) {
    auto p=reinterpret_cast<const uint8_t*>(&r);
    uint64_t h=1469598103934665603ull;
    for(size_t i=0;i<sizeof r;++i) h=(h^p[i])*1099511628211ull;
    return h;
}
int main(int argc,char** argv) {
    xc::ps5::prime::Budget budget;
    assert(!budget.wait({0,0,0},0));
    assert(budget.wait({925,0,0},30));
    assert(budget.wait({925,924,0},11000));
    assert(budget.wait({925,924,0},23000));
    assert(!budget.wait({925,924,0},101000));
    assert(!xc::ps5::prime::Budget{}.wait({925,924,1},11010));
    assert(xc::ps5::prime::Budget{}.wait({925,924,0},75000));
    assert(!xc::ps5::prime::Budget{}.wait({925,925,0},31000));
    std::vector<Record> records;
    std::unordered_set<uint64_t> seen;
    std::unordered_multimap<uint64_t,size_t> index;
    auto add=[&]{ return merge<Record>(records,seen,index,digest); };
    assert(add()==std::size(recipes));
    const auto links=index.size();
    assert(links>=records.size() && add()==0 && index.size()==links);
    for(const auto& [id,n]:index) {
        const auto& r=records.at(n);
        assert(id && (r.h[0]==id || r.h[1]==id || r.h[2]==id));
    }
    for(const auto& s:states) {
        assert(s.count<=8 && s.attributes<=16 && s.samples==1);
        for(unsigned i=0;i<s.attributes;++i) assert(s.attr[i].binding<16 && s.attr[i].location<16);
        assert(!s.raster[7] && !s.raster[9]);
        for(auto b:s.padding) assert(!b);
    }
    // 私有实机样本可额外逐字节比对，不作为构建或公开测试的依赖。
    if(argc==2) {
        FILE* f=std::fopen(argv[1],"rb");
        assert(f && !std::fseek(f,16,SEEK_SET));
        for(auto& r:records) {
            Record from{};
            assert(std::fread(&from,sizeof from,1,f)==1 && !std::memcmp(&from,&r,sizeof r));
        }
        assert(std::fgetc(f)==EOF && std::feof(f) && !std::fclose(f));
    }
    auto last=records.back();
    records={last};
    seen={digest(last)};
    index.clear();
    assert(add()==std::size(recipes)-1 && !std::memcmp(&records.front(),&last,sizeof last));
    records.resize(1715);
    seen.clear();
    assert(add()==std::size(recipes) && records.size()==1715+std::size(recipes));
    records.resize(limit-1);
    seen.clear();
    assert(add()==1 && records.size()==limit);
    records.resize(limit+1);
    assert(add()==0 && records.size()==limit+1);
}
