// SPDX-License-Identifier: GPL-3.0-or-later
// 输入一段无音频的 4K AV1 IVF，用原生分配器逐帧对照，再模拟中途退出。
#include "movie_pool.hpp"
#include "av1_queue.hpp"
#include <cassert>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <deque>
#include <fstream>
#include <vector>

using namespace xc::ps5;
extern "C" void dav1d_set_cpu_flags_mask(unsigned);
extern "C" unsigned dav1d_cpu_flags;
using Sums=std::vector<uint64_t>;
Sums run(const char* path,bool custom,bool interrupt=false,int bench=0) {
    std::ifstream input(path,std::ios::binary);
    char header[32]{};
    assert(input.read(header,sizeof header) && !std::memcmp(header,"DKIF",4));
    MoviePool pool;
    Dav1dSettings settings;
    dav1d_default_settings(&settings);
    settings.n_threads=8;
    if (custom || bench) pool.configure(settings);
    if (bench) settings.max_frame_delay=bench;
    // 禁用 AVX-512，保证电脑测试与目标机器选用同一档指令。
    dav1d_set_cpu_flags_mask(custom?0x2fu:0u);
    Dav1dContext* dec=nullptr;
    assert(!dav1d_open(&dec,&settings));
    std::deque<MovieFrame> ready;
    Sums sums;
    size_t max_queue=0;
    auto drain=[&] {
        while (true) {
            MovieFrame f;
            auto& pic=f.pic;
            int r=dav1d_get_picture(dec,&pic);
            if (r==DAV1D_ERR(EAGAIN)) break;
            assert(!r && pic.p.w==3840 && pic.p.h==2160 && pic.p.bpc==8 && pic.p.layout==DAV1D_PIXEL_LAYOUT_I420);
            uint64_t sum=0;
            for (int plane=0;!bench && plane<3;++plane) {
                for (int y=0;y<(pic.p.h>>(plane!=0));++y) {
                    const auto* row=static_cast<uint8_t*>(pic.data[plane])+y*pic.stride[plane!=0];
                    for (int x=0;x<(pic.p.w>>(plane!=0));++x) sum=(sum*33)^row[x];
                }
            }
            sums.push_back(sum);
            ready.push_back(std::move(f));
            max_queue=std::max(max_queue,ready.size());
        }
    };
    auto start=std::chrono::steady_clock::now();
    uint32_t size;
    while (input.read(reinterpret_cast<char*>(&size),4)) {
        input.ignore(8);
        while (ready.size()>=((custom || bench)?movie_ahead(3840,2160,24):4)) ready.pop_front();
        Dav1dData data{};
        auto* p=dav1d_data_create(&data,size);
        assert(p && input.read(reinterpret_cast<char*>(p),size));
        while (data.sz) {
            int ret=dav1d_send_data(dec,&data);
            assert(!ret || ret==DAV1D_ERR(EAGAIN));
            drain();
        }
        if (interrupt && sums.size()>=7) break;
    }
    if (!interrupt) drain();
    if (bench) {
        double sec=std::chrono::duration<double>(std::chrono::steady_clock::now()-start).count();
        std::printf("flags=%x delay=%d elapsed=%.3fs fps=%.2f ",custom?dav1d_cpu_flags&0x2fu:0u,bench,sec,sums.size()/sec);
    }
    ready.clear();
    if (interrupt) dav1d_flush(dec);
    dav1d_close(&dec);
    pool.trim();
    std::printf("custom=%d frames=%zu queue=%zu surfaces=%zu peak_kib=%zu held=%zu remaining=%zu\n",
        custom,sums.size(),max_queue,pool.highest,pool.peak>>10,pool.active,pool.mapped);
    assert(!pool.active && !pool.mapped && !pool.misses && (!custom || pool.highest));
#ifdef XC_MOVIE_SIMULATED
    sim::clean();
    if (custom) assert(pool.split && !pool.fallbacks);
#endif
    return sums;
}
int main(int argc,char** argv) {
    assert(argc==2);
    auto base=run(argv[1],false);
    assert(base.size()>=12);
    assert(run(argv[1],true)==base);
    auto early=run(argv[1],true,true);
    assert(early.size()<base.size() && std::equal(early.begin(),early.end(),base.begin()));
    assert(run(argv[1],true)==base);
    if (std::getenv("XC_BENCH_DAV1D")) {
        run(argv[1],false,false,1);
        for (int delay:{1,2,3}) run(argv[1],true,false,delay);
    }
}
