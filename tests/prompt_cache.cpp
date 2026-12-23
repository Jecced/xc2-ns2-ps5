// SPDX-License-Identifier: GPL-3.0-or-later
// 使用合成数据覆盖版本、校验、损坏文件与匹配边界。
#include "prompt_cache.hpp"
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
