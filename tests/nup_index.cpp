// SPDX-License-Identifier: GPL-3.0-or-later
#include "nup_index.hpp"
#include <cassert>
#include <cstring>
#include <thread>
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
    NupIndex resume(e,base);
    assert(resume.bytes()==3);
    resume.note(0,3,3,0);
    resume.note(3,9,3,1);
    resume.note(6,13,4,2);
    assert(resume.publish());
    m.note(3,9,3,1);
    m.note(6,13,4,2);
    NupIndex complete(e,base);
    assert(complete.bytes()==10 && !complete.publish());
    assert(complete.recoverable(0,6) && !complete.recoverable(0,7));
    assert(m.recoverable(0,6) && m.recoverable(1,4) && !m.recoverable(0,7));
    assert(!m.recoverable(9,2) && !m.recoverable(7,UINT64_MAX));
    int data=open(base.c_str(),O_RDWR|O_CREAT|O_EXCL,0600);
    assert(data>=0 && cache_write(data,0,"---abc---x",10));
    char buf[6]{};
    assert(m.direct(data,1,buf,5) && !std::memcmp(buf,"bcxxx",5));
    assert(!m.direct(data,1,buf,6) && !m.direct(data,9,buf,2));
    assert(m.hits()==1 && m.copied()==5);
    assert(complete.direct(data,1,buf,5) && !std::memcmp(buf,"bcxxx",5));
    assert(!complete.direct(data,1,buf,6) && !complete.direct(data,9,buf,2));
    assert(!close(data));
    auto wrong=e;
    wrong.tag++;
    assert(!NupIndex(wrong,base).bytes());
    int fd=open((base+".blocks-v1-0").c_str(),O_WRONLY);
    assert(fd>=0 && pwrite(fd,"X",1,65)==1 && !close(fd));
    assert(!NupIndex(e,base).bytes());
    // 构造四个连续的原文块。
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
    assert(raw.blocks->direct(data,131072,v.data(),65536) && v[0]==6 && v[65535]==6);
    // 多于 16 条时原路径要临时分配。完整表的并发大读不能被预热线程改写。
    Entry wide{40,0,160,1,456};
    NupIndex writing(wide,base+".wide");
    for (unsigned i=0;i<40;i++) {
        unsigned char value=i+1;
        assert(cache_write(data,i*4+3,&value,1));
        writing.note(i,i*4+3,1,0);
    }
    assert(writing.publish());
    NupIndex ready(wide,base+".wide");
    auto read_many=[&](NupIndex& table) {
        unsigned char data_out[34]{};
        assert(table.direct(data,3,data_out+1,32));
        assert(!data_out[0] && !data_out[33]);
        for (unsigned i=1;i<=32;i++) assert(data_out[i]==i+3);
    };
    read_many(writing);
    std::vector<std::thread> readers;
    for (unsigned t=0;t<4;t++) readers.emplace_back([&]{
        for (int i=0;i<80;i++) read_many(ready);
    });
    for (unsigned i=0;i<2000;i++) {
        ready.note(i%40,3+(i%40)*4,1,0);
        assert(!ready.publish() && ready.bytes()==40 && ready.recoverable(0,40));
    }
    for (auto& t:readers) t.join();
    assert(ready.hits()==320 && ready.copied()==320*32);
    assert(!close(data));
}
