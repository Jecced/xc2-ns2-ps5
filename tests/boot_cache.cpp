// SPDX-License-Identifier: GPL-3.0-or-later
#include "boot_cache.hpp"
#include <cassert>
#include <cstring>
#include <fstream>
#include <thread>
using namespace xc::pack;
int main(int argc,char** argv) {
    assert(argc==2);
    std::string path=argv[1];
    std::array<uint8_t,64> id{1};
    Entry a{1ull<<35,13,10,1,71},b=a;
    b.tag++;
    constexpr uint64_t pos=1ull<<34;
    char sample[]="sample",out[7]{};
    auto build=[&]{
        BootCache c;
        assert(!std::strcmp(c.start(path,id),"recording"));
        c.remember(a,pos,sample,7);
        c.remember(a,pos,sample,7);
        c.remember(a,pos,sample,200ull<<20);
        auto s=c.finish();
        assert(s.records==1 && s.bytes==7 && s.saved);
    };
    build();
    {
        BootCache c;
        assert(!std::strcmp(c.start(path,id),"ready"));
        assert(!c.get(b,pos,out,7) && !c.get(a,pos+1,out,7));
        auto verify=[&]{ char buf[7]; for (int i=0;i<100;++i)
            assert(c.get(a,pos,buf,7) && !std::memcmp(buf,sample,7)); };
        std::thread t(verify); verify(); t.join();
        assert(c.finish().hits==200);
    }
    id[1]++;
    build();
    assert(!truncate(path.c_str(),8));
    build();
    std::fstream f(path,std::ios::in|std::ios::out|std::ios::binary);
    f.seekp(96); f.put('!'); f.close();
    BootCache c;
    assert(!std::strcmp(c.start(path,id),"ready"));
    assert(!c.get(a,pos,out,7) && c.finish().bad==1);
    build();
    std::puts("启动缓存跨启动、并发、换包、截断、损坏重建与容量边界通过");
}
