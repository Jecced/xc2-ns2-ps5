// SPDX-License-Identifier: GPL-3.0-or-later
// 仅运行可独立测试的公开代码。只在构建时指定的新测试目录创建一次性结果文件。
#include "xc2ns2/xc2ns2_game.h"
#include <xc/pacing.hpp>
#include <xc/runtime.hpp>
#include <dav1d/dav1d.h>
#include <vorbis/codec.h>
#include <fcntl.h>
#include <unistd.h>
#include <cstdio>
#include <cstring>
#include <cmath>
#include "fixture.inc"

static bool video() {
    Dav1dSettings s{};
    dav1d_default_settings(&s);
    s.n_threads=1;
    s.max_frame_delay=1;
    Dav1dContext* c=nullptr;
    if (dav1d_open(&c,&s)<0) return false;
    Dav1dData data{};
    Dav1dPicture pic{};
    auto* bytes=dav1d_data_create(&data,sizeof red);
    if (bytes) std::memcpy(bytes,red,sizeof red);
    bool ok=bytes && dav1d_send_data(c,&data)==0 && dav1d_get_picture(c,&pic)==0;
    if (ok) {
        auto y=*static_cast<unsigned char*>(pic.data[0]);
        ok=pic.p.w==64 && pic.p.h==64 && pic.p.bpc==8 && y>=78 && y<=84;
        dav1d_picture_unref(&pic);
    }
    dav1d_data_unref(&data);
    dav1d_close(&c);
    return ok;
}

static int audio() {
    ogg_sync_state sync{};
    ogg_stream_state stream{};
    ogg_page page{};
    ogg_packet packet{};
    vorbis_info info{};
    vorbis_comment comments{};
    vorbis_dsp_state dsp{};
    vorbis_block block{};
    ogg_sync_init(&sync);
    auto* buf=ogg_sync_buffer(&sync,sizeof tone);
    if (!buf) return -1;
    std::memcpy(buf,tone,sizeof tone);
    ogg_sync_wrote(&sync,sizeof tone);
    if (ogg_sync_pageout(&sync,&page)!=1 || ogg_stream_init(&stream,ogg_page_serialno(&page))) return -2;
    vorbis_info_init(&info);
    vorbis_comment_init(&comments);
    int packets=0,samples=0;
    float peak=0;
    do {
        if (ogg_stream_pagein(&stream,&page)) return -3;
        while (ogg_stream_packetout(&stream,&packet)==1) {
            if (++packets<=3) {
                if (vorbis_synthesis_headerin(&info,&comments,&packet)) return -4;
                if (packets==3 && (info.rate!=48000 || vorbis_synthesis_init(&dsp,&info) ||
                                   vorbis_block_init(&dsp,&block))) return -5;
                continue;
            }
            if (vorbis_synthesis(&block,&packet) || vorbis_synthesis_blockin(&dsp,&block)) return -6;
            float** pcm=nullptr;
            int n=vorbis_synthesis_pcmout(&dsp,&pcm);
            if (n<0) return -7;
            for (int i=0;i<n;++i) peak=std::fmax(peak,std::fabs(pcm[0][i]));
            samples+=n;
            vorbis_synthesis_read(&dsp,n);
        }
    } while (ogg_sync_pageout(&sync,&page)==1);
    if (packets>=3) {
        vorbis_block_clear(&block);
        vorbis_dsp_clear(&dsp);
    }
    vorbis_comment_clear(&comments);
    vorbis_info_clear(&info);
    ogg_stream_clear(&stream);
    ogg_sync_clear(&sync);
    return peak>0.08f && peak<0.2f ? samples : -8;
}

int main() {
    int fd=open(XC_REPORT,O_WRONLY|O_CREAT|O_EXCL,0644);
    if (fd<0) return 1;
    auto log=[&](const char* msg) { write(fd,msg,std::strlen(msg)); };
    log("xc2-ps5 smoke v1\n");
    nxrt_register_game_xc2ns2_core();
    const auto& g=nxrt::game::info();
    bool ok=g.program_id==0x0100e95004038000ull && g.platform==nxrt::game::Platform::Switch2 &&
            g.movie_video_decoder && g.title_defaults;
    log(ok ? "xc2_core=ok\n" : "xc2_core=fail\n");
    for (unsigned fps : {30u,47u,55u,60u}) {
        xc::Pacer p;
        xc::Settings cfg{xc::Method::mihawk,xc::Mode::adaptive,{2560,1440}};
        ok &= p.configure(cfg);
        for (unsigned i=0;i<=fps*10;i++) {
            xc::Decision d{};
            ok &= p.begin({1+1000000000ull*i/fps,cfg.workspace},d);
            ok &= p.finish(true,d.generate);
        }
        ok &= p.stats().out()==601 && p.stats().real==10*fps+1;
    }
    xc::FrameTimes times;
    for (int i=0;i<240;++i) times.push(i<235 ? 16666667 : 22000000);
    ok &= times.summarize().p99_us==22000;
    log(ok ? "scheduler_and_timing=ok\n" : "scheduler_or_core=fail\n");
    xc::Haptics h;
    int16_t pcm[512]{};
    bool vibr=h.render({.6f,80},{.4f,160},90,pcm);
    unsigned nonzero=0;
    for (auto v:pcm) nonzero+=v!=0;
    vibr &= nonzero>100;
    log(vibr ? "haptic_pcm=ok\n" : "haptic_pcm=fail\n");
    auto av1=video();
    log(av1 ? "av1_64x64=ok\n" : "av1_64x64=fail\n");
    int n=audio();
    char line[64];
    std::snprintf(line,sizeof line,"vorbis_samples=%d\n",n);
    log(line);
    ok &= vibr && av1 && n==4800;
    log(ok ? "PASS\n" : "FAIL\n");
    close(fd);
    return ok ? 0 : 2;
}
