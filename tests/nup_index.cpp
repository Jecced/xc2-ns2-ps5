// SPDX-License-Identifier: GPL-3.0-or-later
#include "nup_index.hpp"
#include "nup_ahead.hpp"
#include <chrono>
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
    // 连续访问触发预读，跨两个原文块，析构等待后台任务结束。
    Entry raw{4*131072,0,4*(131072+3),1,789};
    raw.blocks=std::make_shared<NupIndex>(raw,base+".raw");
    data=open(base.c_str(),O_RDWR);
    std::vector<uint8_t> v(131072);
    for (unsigned i=0;i<4;i++) {
        std::fill(v.begin(),v.end(),i+5);
        assert(cache_write(data,i*131075+3,v.data(),v.size()));
        raw.blocks->note(i*131072,i*131075+3,131072,0);
    }
    // 非对齐跨块读取必须跳过压缩流块头，不能污染前后哨兵。
    for (size_t start:{0u,1u,8192u,131071u}) {
        std::vector<uint8_t> copy(raw.size-start+2,0xee);
        assert(raw.blocks->direct(data,start,copy.data()+1,copy.size()-2));
        assert(copy.front()==0xee && copy.back()==0xee);
        for (size_t i=1;i+1<copy.size();i++) assert(copy[i]==5+(i-1+start)/131072);
    }
    {
        NupAhead a(data);
        assert(!a.copy(raw,0,v.data(),65536));
        assert(!a.copy(raw,65536,v.data(),65536));
        for (int i=0;i<100 && !a.copy(raw,131072,v.data(),65536);i++)
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        assert(a.count() && a.attempts() && v[0]==6 && v[65535]==6);
    }
    assert(!close(data));
}
