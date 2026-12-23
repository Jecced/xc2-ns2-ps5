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
    auto wrong=e;
    wrong.tag++;
    assert(!NupIndex(wrong,base).bytes());
    int fd=open((base+".blocks-v1-0").c_str(),O_WRONLY);
    assert(fd>=0 && pwrite(fd,"X",1,65)==1 && !close(fd));
    assert(!NupIndex(e,base).bytes());
}
