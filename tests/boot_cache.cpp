// SPDX-License-Identifier: GPL-3.0-or-later
#include "boot_cache.hpp"
#include "audio_pages.hpp"
#include "seek.hpp"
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
    {
        const auto stage=path+".initial";
        assert(!std::remove(stage.c_str()) || errno==ENOENT);
        {
            BootCache first;
            first.start(stage,id,true);
            assert(first.needs_initial() && !first.checkpoint());
            first.remember(a,pos,sample,7);
            assert(first.checkpoint() && !first.needs_initial());
            assert(first.get(a,pos,out,7) && !std::memcmp(out,sample,7));
            // 模拟未收集完启动轨迹就退出。
        }
        {
            BootCache next;
            assert(!std::strcmp(next.start(stage,id,true),"extending"));
            assert(!next.get(b,pos,out,7));
            assert(next.get(a,pos,out,7) && !std::memcmp(out,sample,7));
            next.remember(b,pos,sample,7);
            auto stats=next.finish();
            assert(stats.saved && stats.records==2);
        }
        BootCache reuse;
        assert(!std::strcmp(reuse.start(stage,id,true),"ready"));
        assert(reuse.get(a,pos,out,7) && reuse.get(b,pos,out,7));
        assert(!std::remove(stage.c_str()));
    }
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
    {
        BootCache ro;
        assert(ro.open_readonly(path,id));
        assert(!ro.get(a,pos,out,7) && !ro.ready() && access(path.c_str(),F_OK)==0);
        BootCache missing;
        assert(!missing.open_readonly(path+".missing",id) && access((path+".missing.partial").c_str(),F_OK)!=0);
    }
    BootCache c;
    assert(!std::strcmp(c.start(path,id),"ready"));
    assert(!c.get(a,pos,out,7) && c.finish().bad==1);
    build();
    std::puts("启动缓存跨启动、并发、换包、截断、损坏重建与容量边界通过");
    id[1]++;
    std::vector<uint8_t> block(1u<<20,73);
    {
        BootCache c;
        assert(!std::strcmp(c.start(path,id),"recording"));
        c.remember(a,0,sample,7);
        c.remember(a,7,block.data(),block.size());
        c.remember(a,pos,block.data(),block.size()-1);
        c.remember(a,pos+block.size(),sample,7);
        assert(c.finish().saved);
    }
    BootCache c2;
    assert(!std::strcmp(c2.start(path,id),"ready"));
    std::vector<uint8_t> buf(block.size());
    assert(c2.get(a,7,buf.data(),buf.size()) && buf==block);
    assert(c2.get(a,pos,buf.data(),buf.size()-1));
    assert(c2.get(a,pos+block.size(),out,7) && !std::memcmp(sample,out,7));
    std::puts("大块直写与小记录合并跨边界回读通过");
    // 冷启动读页边界，第二次用完全不同的偏移和长度，且不提供原始输入描述符。
    const auto source=path+".frame";
    const auto cache=path+".pages";
    std::vector<uint8_t> plain(65536+937);
    for (size_t j=0;j<plain.size();++j) plain[j]=uint8_t(j*19+(j>>8));
    // 使用不压缩的单块 Zstd 帧，测试只需链接解码库。
    std::vector<uint8_t> packed={0x28,0xb5,0x2f,0xfd,0,0x38};
    unsigned field=(plain.size()<<3)|1;
    for (unsigned k:{0,8,16}) packed.push_back(uint8_t(field>>k));
    packed.insert(packed.end(),plain.begin(),plain.end());
    std::ofstream(source,std::ios::binary).write(reinterpret_cast<const char*>(packed.data()),packed.size());
    Entry e{plain.size(),0,packed.size(),1,123};
    int input=open(source.c_str(),O_RDONLY);
    assert(input>=0);
    {
        Reader r(input,"");
        BootCache cold;
        assert(!std::strcmp(cold.start(cache,id),"recording"));
        assert(r.grouped(e,65535,out,7,&cold));
        assert(!std::memcmp(out,plain.data()+65535,7));
        auto stats=cold.finish();
        assert(stats.saved && stats.records==2 && stats.bytes==plain.size());
    }
    close(input);
    {
        Reader r(-1,"");
        BootCache hot;
        assert(!std::strcmp(hot.start(cache,id),"ready"));
        for (size_t at:{128,65504,66000}) {
            uint8_t bytes[320];
            assert(r.grouped(e,at,bytes,sizeof bytes,&hot));
            assert(!std::memcmp(bytes,plain.data()+at,sizeof bytes));
        }
        auto stats=hot.finish();
        assert(stats.hits==2 && !stats.misses && !stats.bad);
        e.tag++;
        assert(!r.grouped(e,123,out,7,&hot));
    }
    std::puts("小读跨启动复用整页、跨页拼接、尾页与换版隔离通过");
    const auto audio=path+".audio";
    Index idx;
    idx.archive_id=id;
    auto& tree=idx.images[0];
    tree["sound/se.pck"]=a;
    tree["sound/music.pck"]=b;
    {
        BootCache writer;
        assert(!std::strcmp(writer.start(audio,id),"recording"));
        unsigned value=1;
        for (auto site:audio_sites) {
            std::vector<uint8_t> bytes(site.bytes(),value++);
            writer.remember(tree.at(site.name),site.page(),bytes.data(),bytes.size());
        }
        assert(writer.finish().saved);
    }
    AudioPages loaded;
    assert(loaded.load(idx,audio) && !loaded.hits());
    unsigned value=1;
    for (auto site:audio_sites) {
        const auto& file=tree.at(site.name);
        assert(!loaded.copy(file,site.page()-1,out,7));
        assert(!loaded.copy(file,site.page()+site.bytes()-6,out,7));
        assert(!loaded.copy(file,UINT64_MAX,out,7));
        assert(!loaded.copy(Entry(file),site.request,out,7));
        assert(loaded.copy(file,site.request+32768,out,7) && unsigned(out[6])==value++);
    }
    assert(loaded.hits()==7);
    Index other=idx;
    ++other.images.at(0).at("sound/music.pck").tag;
    AudioPages fallback;
    assert(!fallback.load(other,audio));
    assert(!fallback.copy(other.images.at(0).at("sound/se.pck"),audio_sites[0].request,out,7));
    assert(!truncate(audio.c_str(),8));
    assert(!fallback.load(idx,audio) && access(audio.c_str(),F_OK)==0);
    std::puts("三段音频跨页命中、越界、错包和截断只读回退通过");
    // 用 320 MiB 逻辑长度的重复块触发 9 个定位点，不依赖外部游戏数据。
    {
        constexpr unsigned block=128*1024, count=2560;
        std::vector<uint8_t> z{0x28,0xb5,0x2f,0xfd,0,0x58};
        for (unsigned i=0;i<count;++i) {
            unsigned word=(block<<3)|2u|(i+1==count);
            for (int k:{0,8,16}) z.push_back(uint8_t(word>>k));
            z.push_back(uint8_t(i%251));
        }
        std::string src=path+".rle";
        std::ofstream(src,std::ios::binary).write(reinterpret_cast<const char*>(z.data()),z.size());
        int fd=open(src.c_str(),O_RDONLY);
        assert(fd>=0 && !unlink(src.c_str()));
        for (bool disk:{false,true}) {
            Reader r(fd,disk?path+".seek":"");
            Entry file{block*count,0,z.size(),1};
            // 先从流中间独立解出跨块的 4 字节。普通索引及后续预热不应受到影响。
            std::atomic<unsigned> stop{};
            constexpr unsigned i=2182;
            constexpr uint64_t pos=(i+1)*block-2;
            constexpr Segment seg{6+4*i,6+4*(i+2),block*i};
            uint8_t sample[4]{};
            assert(r.section(file,seg,pos,sample,sizeof sample,stop));
            assert(sample[0]==i%251 && sample[1]==i%251 &&
                   sample[2]==(i+1)%251 && sample[3]==(i+1)%251);
            stop=1;
            assert(!r.section(file,seg,pos,sample,sizeof sample,stop));
            stop=0;
            assert(!r.section(file,seg,seg.base-1,sample,sizeof sample,stop));
            assert(!r.section(file,seg,file.size-1,sample,sizeof sample,stop));
            assert(!r.section(file,{seg.start,seg.end-1,seg.base},pos,sample,sizeof sample,stop));
            assert(!r.section(file,{seg.start,seg.end+4,seg.base},pos,sample,sizeof sample,stop));
            assert(!r.section(file,{seg.start,seg.end,0},pos,sample,sizeof sample,stop));
            assert(!r.section(file,{0,seg.end,seg.base},pos,sample,sizeof sample,stop));
            assert(!r.resident_history() && !r.spilled_history() && !r.warmed());
            assert(r.warm(file,file.size,true));
            for (int i=0;i<5000 && r.warmed()!=file.size;++i)
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            assert(r.warmed()==file.size && r.resident_history()==(16u<<20));
            assert(r.spilled_history()==(disk?(2u<<20):0));
            for (unsigned i:{2311u,40u,2510u}) {
                uint8_t v=0;
                assert(r.read(file,i*block+1024,&v,1) && v==i%251);
            }
        }
        close(fd);
        std::puts("稀疏历史窗口限额、临时文件回读及无盘降级通过");
    }
}
