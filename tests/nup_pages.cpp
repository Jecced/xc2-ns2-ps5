// SPDX-License-Identifier: GPL-3.0-or-later
#include "nup_pages.hpp"
#include <cassert>
#include <thread>
using namespace xc::pack;
int main(int argc,char** argv) {
    assert(argc==2);
    std::string base=argv[1];
    constexpr size_t page=65536;
    Entry e{3*page+9,0,200,1,100};
    e.blocks=std::make_shared<NupIndex>(e,base);
    auto test=[&](NupPages& p,size_t pos,size_t len) {
        size_t misses=0;
        std::vector<uint8_t> v(len);
        assert(p.serve(e,pos,v.data(),len,[&](size_t at,void* out,size_t n){
            ++misses;
            std::memset(out,at/page+1,n);
            return true;
        }));
        for (size_t j=0;j<len;++j) assert(v[j]==(pos+j)/page+1);
        return misses;
    };
    auto old=base+".sparse";
    {
        NupPages p(old,4);
        assert(!p.ready() && test(p,0,page)==1);
    }
    // 构造旧版从末槽开始写的布局。
    {
        int f=open(old.c_str(),O_RDWR);
        struct stat st{};
        assert(f>=0 && !fstat(f,&st) && st.st_size==4*48+page);
        uint8_t row[48]{},empty[48]{};
        std::vector<uint8_t> v(page);
        assert(fetch(f,0,row,sizeof row) && fetch(f,4*48,v.data(),page));
        assert(cache_write(f,3*48,row,sizeof row) && cache_write(f,0,empty,sizeof empty));
        assert(cache_write(f,4*48+3*page,v.data(),page) && !close(f));
        NupPages p(old,4);
        assert(p.ready() && test(p,0,page)==0);
        assert(!stat(old.c_str(),&st) && st.st_size==4*48+page);
    }
    {
        NupPages p(base,2);
        assert(test(p,page-1,2)==2);
        assert(test(p,0,page)==0);
        assert(test(p,2*page,1)==1);
        assert(test(p,0,7)==0);
    }
    {
        NupPages p(base,2);
        assert(test(p,0,page)==0);
        assert(test(p,page,5)==1);
        assert(test(p,3*page,9)==1);
        assert(test(p,3*page,4)==0);
    }
    int fd=open(base.c_str(),O_WRONLY);
    std::vector<uint8_t> zero(2*page);
    assert(fd>=0 && cache_write(fd,2*48,zero.data(),zero.size()) && !close(fd));
    NupPages p(base,2);
    assert(test(p,3*page,9)==1);
    auto stress=[&](int a){
        for(int i=0;i<80;i++) test(p,((a+i)%3)*page+5,page);
    };
    std::thread a(stress,0),b(stress,1);
    a.join(); b.join();
    std::puts("pages OK");
}
