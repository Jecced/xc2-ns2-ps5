// SPDX-License-Identifier: GPL-3.0-or-later
// 使用合成数据覆盖版本、校验、损坏文件与匹配边界。
#include "prompt_cache.hpp"
#include "prompt_batch.hpp"
#include <cassert>
#include <cstring>
#include <fstream>

int main(int argc,char** argv) {
    using namespace xc::prompt;
    assert(argc==2);
    const std::string path=argv[1];
    Id id{};
    Features a{},b{};
    std::vector<uint8_t> v(push_length);
    for (size_t i=0;i<a.size();++i) {
        v[0]=uint8_t(i);
        const auto n=i<4?lengths[i]:push_length;
        a[i]=identify(v.data(),n);
        assert(a[i].matches(v.data(),n) && !a[i].matches(v.data(),1));
        v[n-1]^=1;
        assert(!a[i].matches(v.data(),n));
        v[n-1]^=1;
    }
    assert(!save(path,id,a));
    struct Query {
        uint32_t width=192,height=160,layers=1;
        size_t size=push_length;
        int nvn_format=0;
        const uint8_t* data=nullptr;
        const Signature* fingerprint=nullptr;
    };
    Query queries[12];
    for(size_t i=0;i<12;i++) queries[i].fingerprint=&a[i];
    const std::vector<uint32_t> skip{7};
    Batch<Query> scan(queries,12,skip);
    assert(scan.can_use_index());
    assert(indexed(512,256) && indexed(384,192) && indexed(576,144) && indexed(184,40));
    queries[4].width=193;
    assert(!scan.can_use_index());
    queries[4].size=0;
    assert(scan.can_use_index());
    queries[4].width=192;
    queries[4].size=push_length;
    assert(!scan.candidate(7,192,160,1) && !scan.candidate(3,192,160,2));
    assert(scan.candidate(3,192,160,1) && !scan.candidate(3,192,161,1));
    scan.match(3,192,160,1,1,v.data(),v.size()-1);
    assert(scan.results[11].empty());
    scan.match(3,192,160,1,1,v.data(),v.size());
    for(size_t i=0;i<11;i++) assert(scan.results[i].empty());
    assert(scan.results[11]==std::vector<uint32_t>{3});
    queries[0].fingerprint=nullptr;
    queries[0].data=v.data();
    queries[0].nvn_format=2;
    scan.match(4,192,160,1,1,v.data(),v.size());
    assert(scan.results[0].empty());
    scan.match(5,192,160,1,2,v.data(),v.size());
    assert(scan.results[0]==std::vector<uint32_t>{5});
    id[0]=42;
    assert(!save(path,id,a));
    id[63]=17;
    assert(!load(path,id,b));
    assert(save(path,id,a) && load(path,id,b) && !std::memcmp(&a,&b,sizeof a));
    Record old{version+1,id,a,0};
    old.check=old.checksum();
    std::ofstream(path,std::ios::binary).write(reinterpret_cast<const char*>(&old),sizeof old);
    assert(!load(path,id,b) && save(path,id,a));
    for (auto k:{0,63}) {
        id[k]^=1;
        assert(!load(path,id,b));
        id[k]^=1;
    }
    for (size_t i:{0,90,271}) {
        std::fstream f(path,std::ios::binary|std::ios::in|std::ios::out);
        f.seekg(i);
        char ch=char(f.get()^1);
        f.seekp(i);
        f.put(ch);
        f.close();
        assert(!load(path,id,b) && save(path,id,a));
    }
    std::ofstream(path,std::ios::app).put('x');
    assert(!load(path,id,b));
    assert(!truncate(path.c_str(),24) && !load(path,id,b));
    assert(save(path,id,a) && load(path,id,b));
    std::puts("缓存匹配、失效、截断、超长、损坏及重建测试通过");
}
