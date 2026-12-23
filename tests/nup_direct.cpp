// SPDX-License-Identifier: GPL-3.0-or-later
// 只读本机自备增强版和目录副本，输出缓存放在私有临时目录。
#include "nup_index.hpp"
#include "seek.hpp"
#include <cassert>
#include <chrono>
#include <cstdlib>
#include <random>
#include <thread>
using namespace xc::pack;
int main(int argc,char** argv) {
    assert(argc==3);
    std::string base=argv[1],tmp=argv[2];
    int fd=open((base+"/input.nup").c_str(),O_RDONLY);
    int flat=open((base+"/game/program/1/romfs/bf2.ard").c_str(),O_RDONLY);
    Index index;
    assert(fd>=0 && flat>=0 && parse(fd,index));
    auto e=index.images.at(0).at("bf2.ard");
    e.blocks=std::make_shared<NupIndex>(e,tmp);
    if (e.blocks->bytes()!=e.size) {
        Reader r(fd,tmp+".scratch",2048ull<<20,1);
        assert(r.warm(e,e.size,true));
        for (int i=0;i<18000 && r.warmed()!=e.size;++i)
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        assert(r.warmed()==e.size && e.blocks->bytes()==e.size);
    }
    e.blocks=std::make_shared<NupIndex>(e,tmp);
    assert(e.blocks->bytes()==e.size);
    std::mt19937_64 rng(58);
    auto check=[&](uint64_t at,size_t len) {
        std::vector<uint8_t> a(len),b(len);
        if (!e.blocks->direct(fd,at,a.data(),len)) return false;
        assert(fetch(flat,at,b.data(),len) && a==b);
        return true;
    };
    for (int i=0;i<64;++i) check(rng()%(e.size-(1<<20)),256*1024);
    std::printf("direct=%llu/64\n",(unsigned long long)e.blocks->hits());
    assert(e.blocks->hits() && check(15070358704ull,48));
    assert(check(12270946032ull,524288) && check(12272518896ull,524288));
    if (std::getenv("XC_TEST_HISTORY")) {
        Reader r(fd,tmp+".history",0,1);
        assert(r.warm(e,e.size,true));
        for (int i=0;i<18000 && r.warmed()!=e.size;++i)
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        assert(r.warmed()==e.size && r.referenced_history()>0 && !r.scratch_bytes());
        std::vector<uint8_t> a(131071),b(a.size());
        // 倒序跨过每个稀疏定位点，强制解码器重载窗口，不走原文快路径。
        for (uint64_t k=e.size>>27;k;k--) {
            uint64_t pos=(k<<27)+262144;
            if (pos+a.size()>e.size) continue;
            assert(r.read(e,pos,a.data(),a.size()) && fetch(flat,pos,b.data(),b.size()) && a==b);
        }
        std::printf("referenced=%llu MiB\n",(unsigned long long)(r.referenced_history()>>20));
    }
    close(fd); close(flat);
}
