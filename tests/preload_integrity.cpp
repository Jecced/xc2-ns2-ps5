// SPDX-License-Identifier: GPL-3.0-or-later
// 仅写独立的临时目录。覆盖中断、重复标识、伪造资源行及已有目标。
#include "preload.hpp"
#include <cassert>
int main(int argc,char** argv) {
    using xc::compiler::Preload;
    assert(argc==2);
    std::string path=argv[1];
    const uint32_t words[]={0x07230203,0x10600,0,1,0};
    assert(!mkdir((path+".part.0").c_str(),0700));
    {
        Preload pack;
        assert(pack.begin(path));
        assert(pack.add(1,words,""));
        assert(!pack.add(1,words,""));
        assert(!pack.finish());
    }
    assert(access(path.c_str(),F_OK)!=0 && access((path+".part.1").c_str(),F_OK)!=0);
    assert(!rmdir((path+".part.0").c_str()));
    {
        Preload pack;
        assert(pack.begin(path));
        assert(!pack.add(1,words,"a\nb"));
        assert(!pack.finish());
    }
    {
        Preload pack;
        assert(pack.begin(path));
        assert(pack.add(1,words,"cb0=s0b1"));
        assert(!pack.finish());
    }
    assert(!symlink("/dev/null",path.c_str()));
    assert(!Preload().begin(path));
    assert(!unlink(path.c_str()));
    assert(!mkdir(path.c_str(),0700));
    assert(!Preload().begin(path));
    assert(!rmdir(path.c_str()));
}
