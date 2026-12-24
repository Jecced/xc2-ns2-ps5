// SPDX-License-Identifier: GPL-3.0-or-later
// 用内存模拟长 Zstd 单帧，记录预取范围。无需游戏输入或展开目录。
#include "seek.hpp"
#include "readers.hpp"
#include <algorithm>
#include <atomic>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <thread>

namespace {
constexpr size_t MiB=1<<20;
constexpr uint64_t origin=(1ull<<33)+713;
std::vector<uint8_t> frame{0x28,0xb5,0x2f,0xfd,0,0x58}; // 2 MiB 窗口，大小未知
std::thread::id host=std::this_thread::get_id();
std::atomic<unsigned> jobs{};
std::atomic<bool> fail{};
uint8_t sample(size_t pos) { return uint8_t(pos*37+(pos>>17)+(pos>>26)); }
}
namespace xc::pack {
bool fetch(int fd,uint64_t offset,void* dst,size_t count) {
    assert(fd==11 && offset>=origin);
    auto pos=offset-origin;
    assert(pos<=frame.size() && count<=frame.size()-pos);
    if (std::this_thread::get_id()!=host) {
        assert(count<=4*MiB);
        ++jobs;
        if (fail && pos>=5*MiB) return false;
    }
    std::memcpy(dst,frame.data()+pos,count);
    return true;
}
}
int main() {
    using namespace xc::pack;
    constexpr size_t total=76*MiB+127;
    frame.reserve(total+32768);
    for (size_t pos=0;pos<total;) {
        size_t n=std::min<size_t>(128*1024,total-pos);
        // 下一块头的首字节紧贴初始缓冲区末尾。后续边界分割块内容。
        if (frame.size()<MiB-1) n=std::min(n,MiB-1-frame.size()-3);
        unsigned word=(n<<3)|(pos+n==total);
        for (auto k:{0,8,16}) frame.push_back(uint8_t(word>>k));
        for (size_t i=0;i<n;++i) frame.push_back(sample(pos+i));
        pos+=n;
    }
    Entry e{total,origin,frame.size(),1};
    Reader reader(11,"");
    auto check=[&](size_t pos,size_t len) {
        std::vector<uint8_t> out(len);
        assert(reader.read(e,pos,out.data(),len));
        for (size_t i=0;i<len;++i) assert(out[i]==sample(pos+i));
    };
    check(123,8192);
    assert(jobs==0);
    check(33*MiB+7,5*MiB);
    assert(jobs>=8);
    check(39*MiB,2*MiB);
    check(17,9);
    fail=true;
    uint8_t byte{};
    assert(!reader.read(e,60*MiB,&byte,1));
    fail=false;
    check(total-1023,1023);
    check(MiB-100,8192);
    e.stored-=1;
    assert(!reader.read(e,total-1,&byte,1));
    assert(reader.scratch_bytes()==0);
    e.stored+=1;
    {
        Reader warm(11,"");
        assert(!warm.warm(e,total+1));
        assert(warm.warm(e,40*MiB));
        assert(!warm.warm(e,40*MiB));
        for (int i=0;i<5000 && !warm.warmed();++i)
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        assert(warm.warmed()>=40*MiB);
        for (size_t pos:{42*MiB+17,MiB-9,total-1})
            assert(warm.read(e,pos,&byte,1) && byte==sample(pos));
    }
    for (int i=0;i<10;++i) {
        Reader warm(11,"");
        assert(warm.warm(e,64*MiB));
        if (i%2) {
            std::this_thread::sleep_for(std::chrono::milliseconds(i));
            assert(warm.read(e,MiB+7,&byte,1) && byte==sample(MiB+7));
        }
    }
    std::puts("后台预热完成、前台抢占、回读与提前退出通过");
    {
        Reader warm(11,"");
        assert(warm.warm(e,total,true));
        for (size_t j=0;j<4;++j) {
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
            const auto pos=(j+1)*MiB+71;
            assert(warm.read(e,pos,&byte,1) && byte==sample(pos));
        }
        for (int i=0;i<5000 && warm.warmed()<total;++i)
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        assert(warm.warmed()==total);
        assert(warm.scratch_bytes()==0);
        jobs=0;
        // 64 MiB 处的内存定位点应避免从开头做长跳读。
        assert(warm.read(e,65*MiB+3,&byte,1) && byte==sample(65*MiB+3));
        assert(jobs==0);
        assert(warm.read(e,37,&byte,1) && byte==sample(37));
    }
    std::puts("索引被抢占后继续至末尾并回读通过");
    {
        Reader sparse(11,"",0,2,2*MiB);
        assert(sparse.warm(e,total,true));
        for (int i=0;i<5000 && sparse.warmed()<total;++i)
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        assert(sparse.warmed()==total && sparse.resident_history()==2*MiB);
        assert(sparse.read(e,35*MiB,&byte,1) && byte==sample(35*MiB));
    }
    {
        Reader audio(11,"",0,2,4*MiB);
        assert(audio.read(e,65*MiB,&byte,1));
        jobs=0;
        // 两个 2 MiB 窗口已耗尽预算。回读 33 MiB 仍可利用第二个定位点。
        assert(audio.read(e,33*MiB+17,&byte,1) && byte==sample(33*MiB+17));
        assert(jobs==0 && audio.scratch_bytes()==0);
    }
    {
        Readers r(11,"/dev/null/test");
        assert(&r.select(false,"bf2.ard")==&r.main);
        assert(&r.select(true,"bf2.ard")==&r.addon);
        assert(&r.select(false,"sound/music.pck")==&r.audio);
        assert(&r.select(false,"sound/se.pck")==&r.audio);
        Readers nup(11,"/dev/null/test",true);
        assert(&nup.select(false,"sound/music_ira.pck")==&nup.audio);
        assert(&nup.select(false,"sound/se.pck")==&nup.effects);
        assert(&nup.select(false,"sound/jp.pck")==&nup.voice);
        assert(&nup.select(true,"sound/en.pck")==&nup.addon);
        assert(&r.select(false,"bf2.arh")==&r.other);
        auto run=[&](Reader& lane,size_t base){
            for (size_t pos:{base+MiB,base,base+4096}) {
                uint8_t v=0;
                assert(lane.read(e,pos,&v,1) && v==sample(pos));
            }
        };
        std::thread a(run,std::ref(r.main),4*MiB),b(run,std::ref(r.audio),3*MiB),
                    c(run,std::ref(r.addon),2*MiB);
        run(r.other,MiB);
        a.join(); b.join(); c.join();
        assert(r.history()==0);
    }
    std::puts("四类独立读取器并发读回通过");
    {
        Reader pages(11,"");
        auto compare=[&](size_t pos,size_t len){
            std::vector<uint8_t> v(len);
            assert(pages.grouped(e,pos,v.data(),len));
            for (size_t j=0;j<len;j++) assert(v[j]==sample(pos+j));
        };
        std::thread a(compare,4,48),b(compare,52,48);
        a.join(); b.join();
        assert(pages.page_hits()==1);
        compare(65530,80);
        compare(65538,8192);
        assert(pages.page_hits()==3);
        compare(total-10,10);
        assert(!pages.grouped(e,total,&byte,1));
        Entry flat{frame.size(),origin,frame.size(),0,1};
        assert(pages.grouped(flat,0,&byte,1) && byte==frame[0]);
        assert(pages.grouped(flat,flat.size-1,&byte,1) && byte==frame.back());
        for (size_t j=0;j<12;++j) compare(j*65536,1);
        compare(0,512);
        compare(32768,20000);
    }
    std::puts("并发小读合并、跨页、末页、淘汰与大读旁路通过");
    std::puts("长跳读、跨块、回读、预取失败后重试及截断拒绝通过");
}
