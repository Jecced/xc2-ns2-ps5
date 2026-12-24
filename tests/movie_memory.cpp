// SPDX-License-Identifier: GPL-3.0-or-later
// 输入一段无音频的 4K AV1 IVF，用原生分配器逐帧对照，再模拟中途退出。
#include "movie_pool.hpp"
#include "av1_queue.hpp"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <deque>
#include <fstream>
#include <vector>

using namespace xc::ps5;
using Sums=std::vector<uint64_t>;
Sums run(const char* path,bool custom,bool interrupt=false) {
    std::ifstream input(path,std::ios::binary);
    char header[32]{};
    assert(input.read(header,sizeof header) && !std::memcmp(header,"DKIF",4));
    MoviePool pool;
    Dav1dSettings settings;
    dav1d_default_settings(&settings);
    settings.n_threads=8;
    if (custom) pool.configure(settings);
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
            for (int plane=0;plane<3;++plane) {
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
    uint32_t size;
    while (input.read(reinterpret_cast<char*>(&size),4)) {
        input.ignore(8);
        while (ready.size()>=(custom?movie_ahead(3840,2160,24):4)) ready.pop_front();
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
    ready.clear();
    if (interrupt) dav1d_flush(dec);
    dav1d_close(&dec);
    pool.trim();
    std::printf("custom=%d frames=%zu queue=%zu surfaces=%zu peak_kib=%zu held=%zu remaining=%zu\n",
        custom,sums.size(),max_queue,pool.highest,pool.peak>>10,pool.active,pool.mapped);
    assert(!pool.active && !pool.mapped && !pool.misses && (!custom || pool.highest));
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
}
