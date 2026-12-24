// SPDX-License-Identifier: GPL-3.0-or-later
// 仅从本地游戏包生成私有缓存。输出到新的目录，禁止覆盖。
#include "audio_pages.hpp"
#include "seek.hpp"
#include <cstdio>
using namespace xc::pack;

int main(int argc,char** argv) {
    if (argc!=3) {
        std::fprintf(stderr,"用法：audio-pages 游戏包 新目录\n");
        return 2;
    }
    const int fd=open(argv[1],O_RDONLY);
    Index index;
    if (fd<0 || !parse(fd,index) || mkdir(argv[2],0700)) {
        std::fprintf(stderr,"请核对游戏包和新目录路径\n");
        return 1;
    }
    const auto& tree=index.images.at(0);
    std::string source=cache_prefix(argv[1]);
    std::string dest=std::string(argv[2])+"/"+source.substr(source.rfind('/')+1)+".audio-v2.cache";
    auto cache=std::make_unique<BootCache>();
    if (std::strcmp(cache->start(dest,index.archive_id),"recording")) return 1;
    Reader reader(fd,"",0,2);
    std::vector<std::vector<uint8_t>> samples;
    for (auto site:audio_sites) {
        auto it=tree.find(site.name);
        if (it==tree.end() || it->second.codec!=1 || !it->second.tag) return 1;
        auto& data=samples.emplace_back(site.bytes());
        if (!reader.read(it->second,site.page(),data.data(),data.size())) return 1;
        cache->remember(it->second,site.page(),data.data(),data.size());
    }
    auto st=cache->finish();
    // WSL 挂载的 Windows 卷上，关闭写句柄后再从最终文件核对长度和内容。
    cache.reset();
    if (!st.saved || st.records!=samples.size()) return 1;
    AudioPages pages;
    if (!pages.load(index,dest)) {
        std::fprintf(stderr,"音频缓存读回失败，请核对输出目录和文件长度\n");
        return 1;
    }
    for (size_t i=0;i<samples.size();++i) {
        auto site=audio_sites[i];
        const auto& e=tree.at(site.name);
        std::vector<uint8_t> buf(site.bytes());
        if (!pages.copy(e,site.page(),buf.data(),buf.size()) || buf!=samples[i] ||
            !pages.copy(e,site.request,buf.data(),16384) ||
            std::memcmp(buf.data(),samples[i].data()+(site.request-site.page()),16384) ||
            pages.copy(e,site.page()+1,buf.data(),buf.size())) return 1;
        for (size_t j=0;j<site.length;j+=16384) {
            const auto n=std::min<size_t>(16384,site.length-j);
            if (!pages.copy(e,site.request+j,buf.data(),n) ||
                std::memcmp(buf.data(),samples[i].data()+(site.request-site.page()+j),n)) return 1;
        }
    }
    if (pages.hits()!=7 || close(fd)) return 1;
    std::printf("三段完整读回和连续小读通过，共 %llu 字节\n",
                static_cast<unsigned long long>(st.bytes));
}
