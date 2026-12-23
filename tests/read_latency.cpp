// SPDX-License-Identifier: GPL-3.0-or-later
// 本机读包对照。只读自备原包和原目录，模拟后台索引已完成、启动缓存以外的访问。
#include "seek.hpp"
#include <algorithm>
#include <cstdlib>
#include <chrono>
#include <cstdio>
#include <fcntl.h>
#include <numeric>
#include <random>
#include <thread>
#include <unistd.h>

using namespace xc::pack;
using Clock=std::chrono::steady_clock;
constexpr uint64_t MiB=1ull<<20;

static void report(const char* label,const char* source,std::vector<double>& times) {
    std::sort(times.begin(),times.end());
    const auto n=times.size();
    const auto total=std::accumulate(times.begin(),times.end(),0.);
    std::printf("%s %s n=%zu mean=%.3f median=%.3f p95=%.3f max=%.3f ms\n",
        label,source,n,total/n,(times[(n-1)/2]+times[n/2])*.5,times[(95*n-1)/100],times.back());
}

int main(int argc,char** argv) {
    if (argc!=3 && argc!=4) return 2;
    std::string base=argv[1];
    int fd=open(argc==4?argv[3]:(base+"/input.nup").c_str(),O_RDONLY);
    int flat=open((base+"/game/program/1/romfs/bf2.ard").c_str(),O_RDONLY);
    Index index;
    if (fd<0 || flat<0 || !parse(fd,index)) return 3;
    const auto& e=index.images.at(0).at("bf2.ard");
    if (!e.codec || e.size<1024*MiB) return 4;
    {
        Reader reader(fd,argv[2],2048*MiB,1);
        if (!e.chunks && !reader.warm(e,e.size,true)) return 5;
        const auto limit=Clock::now()+std::chrono::minutes(3);
        while (!e.chunks && reader.warmed()!=e.size) {
            if (Clock::now()>limit) return 6;
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        std::mt19937_64 rng(58);
        auto compare=[&](const char* label,const std::vector<uint64_t>& offsets,size_t len) {
            std::vector<uint8_t> a(len),b(len);
            std::vector<double> direct,packed;
            auto timed=[](std::vector<double>& samples,auto fn) {
                const auto t=Clock::now();
                if (!fn()) std::abort();
                samples.push_back(std::chrono::duration<double,std::milli>(Clock::now()-t).count());
            };
            for (auto off:offsets) {
                auto raw=[&]{timed(direct,[&]{return fetch(flat,off,a.data(),len);});};
                auto nup=[&]{timed(packed,[&]{return reader.grouped(e,off,b.data(),len);});};
                if (direct.size()%2) { raw(); nup(); } else { nup(); raw(); }
                if (a!=b) std::abort();
            }
            report(label,"flat",direct);
            report(label,e.chunks?"xc2pack":"nup",packed);
            std::fflush(stdout);
        };
        std::vector<uint64_t> offsets;
        for (int i=0;i<64;i++) offsets.push_back(rng()%(e.size-MiB));
        compare("random-256K",offsets,256*1024);
        compare("repeat-256K",offsets,256*1024);
        offsets.clear();
        for (int i=0;i<128;i++) offsets.push_back((512+i)*MiB);
        compare("sequential-1M",offsets,MiB);
        offsets.clear();
        for (int i=0;i<256;i++) offsets.push_back(640*MiB+64*i);
        compare("nearby-48B",offsets,48);
    }
    close(fd);
    close(flat);
}
