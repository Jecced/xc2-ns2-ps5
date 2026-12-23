// SPDX-License-Identifier: GPL-3.0-or-later
// 仅本地回归对照使用旧目录。真机读包代码没有此路径。
#include "seek.hpp"
#include <cassert>
#include <cstdio>
#include <fcntl.h>
#include <unistd.h>
#include <random>
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <thread>
using namespace xc::pack;
int main(int argc,char** argv) {
    assert(argc==3 || argc==4);
    std::string base=argv[1];
    int fd=open(argc==4?argv[3]:(base+"/input.nup").c_str(),O_RDONLY);
    Index index;
    assert(fd>=0 && parse(fd,index));
    // 析构读取器、等待预读线程退出后，再关闭输入。
    struct File { int fd; ~File() { close(fd); } } input{fd};
    Reader r(fd,argv[2]);
    // 可选：用真实压缩流建立内存定位表，再从尾部和中段回读，与目录版逐字节比对。
    if (std::getenv("XC_TEST_SPARSE")) {
        const auto& e=index.images.at(0).at("bf2.ard");
        assert(r.warm(e,e.size,true));
        for (int j=0;j<18000 && r.warmed()!=e.size;++j)
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        assert(r.warmed()==e.size && r.scratch_bytes()==0);
        std::puts("后台定位覆盖主归档，未写入临时定位文件");
    }
    std::mt19937_64 rng(42);
    if (std::getenv("XC_TEST_FULL_CHUNKS")) {
        const auto& e=index.images.at(0).at("bf2.ard");
        assert(e.chunks && !r.warm(e,e.size,true));
        int ref=open((base+"/game/program/1/romfs/bf2.ard").c_str(),O_RDONLY);
        assert(ref>=0);
        std::vector<uint8_t> a(4*chunk_size+17),b(a.size());
        for (uint64_t off=0;off<e.size;) {
            size_t len=std::min<uint64_t>(e.size-off,a.size());
            assert(fetch(ref,off,a.data(),len) && r.grouped(e,off,b.data(),len));
            assert(std::equal(a.begin(),a.begin()+len,b.begin()));
            off+=len;
        }
        assert(!r.scratch_bytes());
        close(ref);
        std::printf("全归档一致，%zu 块，%s\n",e.chunks->size(),r.chunk_stats().c_str());
        std::fflush(stdout);
    }
    auto test=[&](const std::string& path,const Entry& e,int count){
        int ref=open((base+"/"+path).c_str(),O_RDONLY);
        assert(ref>=0);
        std::vector<uint8_t> a(300001),b(a.size());
        assert(!r.read(e,e.size,a.data(),1));
        for (int j=0;j<count;++j) {
            uint64_t off=j==0?0:j==1?(e.size>9999?e.size-9999:0):rng()%e.size;
            size_t n=std::min<uint64_t>(a.size(),e.size-off);
            if (!fetch(ref,off,b.data(),n) || !r.read(e,off,a.data(),n) ||
                !std::equal(a.begin(),a.begin()+n,b.begin())) {
                std::fprintf(stderr,"mismatch %s @%llu\n",path.c_str(),(unsigned long long)off);
                std::abort();
            }
        }
        close(ref);
        std::printf("ok %s: %d reads, history %llu\n",path.c_str(),count,(unsigned long long)r.scratch_bytes());
        fflush(stdout);
    };
    for (auto& [name,e]:index.modules) test("game/program/1/exefs/"+name,e,4);
    for (auto name:{"bf2.arh","bf2.ard","sound/music.pck","stream/movie/mv10460100.webm"})
        test(std::string("game/program/1/romfs/")+name,index.images.at(0).at(name),24);
    for (auto& [id,tree]:index.images) if (id) {
        char dir[64];
        snprintf(dir,sizeof dir,"dlc/%016llX/romfs/",(unsigned long long)id);
        auto& [name,e]=*std::max_element(tree.begin(),tree.end(),[](auto& a,auto& b){return a.second.size<b.second.size;});
        test(dir+name,e,12);
    }
    test("game/program/1/romfs/bf2.ard",index.images.at(0).at("bf2.ard"),12);
    assert(r.scratch_bytes()>0 && r.scratch_bytes()<=4ull<<30);
    std::puts(r.chunk_stats().c_str());
}
