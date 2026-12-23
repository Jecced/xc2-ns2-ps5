// SPDX-License-Identifier: GPL-3.0-or-later
#include "nup_index.hpp"
#include <cassert>
#include <cstring>
using namespace xc::pack;
int main(int argc,char** argv) {
    assert(argc==2);
    std::string base=argv[1];
    Entry e{10,0,30,1,123};
    NupIndex m(e,base);
    m.note(1,3,3,0);
    m.note(0,29,3,0);
    assert(!m.bytes());
    m.note(0,3,3,0);
    assert(m.publish() && !m.publish());
    assert(NupIndex(e,base).bytes()==3);
    m.note(3,9,3,1);
    m.note(6,13,4,2);
    assert(m.publish() && NupIndex(e,base).bytes()==10);
    int data=open(base.c_str(),O_RDWR|O_CREAT|O_EXCL,0600);
    assert(data>=0 && cache_write(data,0,"---abc---x",10));
    char buf[6]{};
    assert(m.direct(data,1,buf,5) && !std::memcmp(buf,"bcxxx",5));
    assert(!m.direct(data,1,buf,6) && !m.direct(data,9,buf,2));
    assert(m.hits()==1 && m.copied()==5);
    assert(!close(data));
    auto wrong=e;
    wrong.tag++;
    assert(!NupIndex(wrong,base).bytes());
    int fd=open((base+".blocks-v1-0").c_str(),O_WRONLY);
    assert(fd>=0 && pwrite(fd,"X",1,65)==1 && !close(fd));
    assert(!NupIndex(e,base).bytes());
}
