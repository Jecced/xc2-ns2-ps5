// SPDX-License-Identifier: GPL-3.0-or-later
// 仅运行可独立测试的公开代码。只在构建时指定的新测试目录创建一次性结果文件。
#include "xc2ns2/xc2ns2_game.h"
#include "nxrt/config.h"
#include "paths.hpp"
#include "metrics.hpp"
#include "defaults.hpp"
#include "setup_text.hpp"
#include "pipeline.hpp"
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
#include "imgui.h"
#include "menu_font.inc"

namespace nxrt::services { std::string save_dir(); }
const char* read_profile_language();
bool test_live_language(const char* automatic);
bool test_4k_intent();

static bool font_test() {
    ImGui::CreateContext();
    auto& io=ImGui::GetIO();
    io.IniFilename=io.LogFilename=nullptr;
    ImFontConfig cfg{};
    cfg.FontDataOwnedByAtlas=false;
    auto* f=io.Fonts->AddFontFromMemoryTTF(xc_font,sizeof xc_font,18.f,&cfg);
    bool valid=f && io.Fonts->Build();
    for (auto c:std::u16string(u"异度之刃帧生成小黄鸭自适应低延迟主音量")) valid &= f && f->IsGlyphInFont(c);
    ImGui::DestroyContext();
    return valid;
}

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
    log("xc2-ps5 smoke v4\n");
    bool glyphs=font_test();
    log(glyphs ? "imgui_chinese=ok\n" : "imgui_chinese=fail\n");
    nxrt_register_game_xc2ns2_core();
    const auto& g=nxrt::game::info();
    bool ok=g.program_id==0x0100e95004038000ull && g.platform==nxrt::game::Platform::Switch2 &&
            g.movie_video_decoder && g.title_defaults;
    log(ok ? "xc2_core=ok\n" : "xc2_core=fail\n");
    const auto dir=std::string(XC_REPORT).substr(0,std::string(XC_REPORT).rfind('/'));
    auto ini=dir+"/menu-test.ini",cache=dir+"/sample.cache";
    if (!xc::host::locate(dir).exefs.empty() || access(ini.c_str(),F_OK)==0 ||
        access((ini+".tmp").c_str(),F_OK)==0 || access(cache.c_str(),F_OK)==0) {
        log("not a clean test directory\n");
        close(fd);
        return 3;
    }
    log("missing_input_rejected=ok\n");
    nxrt::config_load_file(ini.c_str());
    xc::ps5::apply_defaults();
    bool defaults=nxrt::config_get_int("xc2","fps")==60 && nxrt::config_get_int("xc2","native_res")==0 &&
        nxrt::config_get_int("gfx","window_width")==3840 && nxrt::config_get_int("gfx","window_height")==2160;
    log(defaults ? "render_defaults=ok\n" : "render_defaults=fail\n");
    ok &= defaults;
    bool paths=nxrt::services::save_dir()=="save" && nxrt::config_get_int("fs","save_backups_recent")==5;
    nxrt::config_set("fs","save_dir","test\\nested\\save");
    paths &= nxrt::services::save_dir()=="test/nested/save";
    log(paths ? "save_paths=ok\n":"save_paths=fail\n");
    ok &= paths;
    bool modes=xc::ps5::resolution_index()==3 && nxrt::config_get_int("threads","host_stack_mb")==2 &&
        nxrt::config_get_int("nvn","present_interval_hz")==60;
    nxrt::config_set("xc2","native_res","1");
    nxrt::config_set("xc2","res_class","2");
    xc::ps5::apply_defaults();
    modes &= xc::ps5::resolution_index()==0 && nxrt::config_get_int("xc2","native_res")==2;
    // 仅用测试目录中的设置。验证引擎向游戏提供的最终语言，而非只读 ini 字符串。
    nxrt::config_set("play","controls",(dir+"/missing-controls.ini").c_str());
    const auto automatic=xc::loading::use_chinese()?"zh-Hans":"en-GB";
    bool languages=!std::strcmp(read_profile_language(),automatic);
    nxrt::config_set("system","language","auto");
    languages &= !std::strcmp(read_profile_language(),automatic);
    for (auto code : {"zh-Hant","ja","en-GB","es","fr","it","ko","de","zh-Hans"}) {
        nxrt::config_set("system","language",code);
        languages &= !std::strcmp(read_profile_language(),code);
    }
    nxrt::config_set("system","language","en-US");
    languages &= !std::strcmp(read_profile_language(),"en-GB");
    nxrt::config_set("system","language","es-419");
    languages &= !std::strcmp(read_profile_language(),"es");
    languages &= test_live_language(automatic);
    log(languages ? "title_languages=ok\n" : "title_languages=fail\n");
    ok &= languages;
    modes &= xc::ps5::save_resolution(1);
    nxrt::config_clear();
    modes &= nxrt::config_load_file(ini.c_str());
    xc::ps5::apply_defaults();
    modes &= xc::ps5::resolution_index()==1 && nxrt::config_get_int("xc2","native_w")==3200 &&
        nxrt::config_get_int("xc2","native_h")==1800 && nxrt::config_get_int("xc2","res_class")==1;
    modes &= xc::ps5::save_resolution(2);
    nxrt::config_clear();
    modes &= nxrt::config_load_file(ini.c_str());
    xc::ps5::apply_defaults();
    modes &= xc::ps5::resolution_index()==2 && test_4k_intent();
    modes &= xc::ps5::save_resolution(3) && nxrt::config_get_int("xc2","res_class")==0 &&
        nxrt::config_get_int("xc2","native_res")==0 && xc::ps5::resolution_index()==3;
    modes &= xc::ps5::save_resolution(0) && nxrt::config_get_int("xc2","res_class")==2 &&
        nxrt::config_get_int("xc2","native_res")==2;
    log(modes ? "render_presets_4k_intent=ok\n" : "render_presets_4k_intent=fail\n");
    ok &= modes;
    bool menu=nxrt::config_write("audio","volume","0.5") &&
              nxrt::config_write("system","language","zh-Hans") &&
              nxrt::config_write("xc2","fps","30") &&
              nxrt::config_write("ps5","vibration","50") &&
              nxrt::config_write("ps5","framegen","1") &&
              nxrt::config_write("ps5","adaptive","true");
    nxrt::config_clear();
    menu &= nxrt::config_load_file(ini.c_str()) && nxrt::config_get_int("ps5","framegen")==1 &&
            nxrt::config_get_bool("ps5","adaptive",false);
    xc::ps5::apply_defaults();
    menu &= nxrt::config_get_str("system","language")=="zh-Hans" && nxrt::config_get_int("xc2","fps")==30 &&
        nxrt::config_get_double("audio","volume")==0.5 && xc::ps5::strength.load()==50;
    menu &= !std::strcmp(read_profile_language(),"zh-Hans") && nxrt::config_get_int("nvn","present_interval_hz")==30;
    xc::ps5::Rumble motor;
    motor.request(0,65535,0,250);
    bool scale=motor.value(1,xc::ps5::strength).low==128 && motor.value(250000000,100)==xc::ps5::Motors{};
    ok &= scale;
    log(scale ? "motor_scale_timeout=ok\n" : "motor_scale_timeout=fail\n");
    log(menu ? "menu_config_reload=ok\n" : "menu_config_reload=fail\n");
    constexpr xc::CacheId id{3,42,1};
    std::array<uint8_t,4> sample{1,3,5,7},readback{};
    auto write_result=xc::save_cache(cache.c_str(),id,sample);
    bool saved=write_result!=xc::WriteResult::failed && xc::load_cache(cache.c_str(),id,readback) &&
          readback==sample && !xc::load_cache(cache.c_str(),{4,42,1},readback);
    log(!saved ? "cache=fail\n" : write_result==xc::WriteResult::durable ?
        "cache=ok_synced\n" : "cache=ok_replaced\n");
    auto name=dir+"/pipeline-test.bin";
    xc::ps5::PipelineKey mock{};
    mock.header.uuid[0]=42;
    std::span<const uint8_t> header(reinterpret_cast<const uint8_t*>(&mock.header),sizeof mock.header);
    std::unique_ptr<uint8_t[]> buffer;
    bool disk=mock.persist(name.c_str(),header)!=xc::WriteResult::failed &&
              mock.restore(name.c_str(),buffer).size()==32;
    ++mock.header.uuid[0];
    disk &= mock.restore(name.c_str(),buffer).empty() && !buffer;
    log(disk ? "mock_pipeline_roundtrip=ok\n" : "mock_pipeline_roundtrip=fail\n");
    ok &= disk;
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
    xc::ps5::Monitor metrics;
    metrics.logging=true;
    for (unsigned i=0;i<=50;++i)
        metrics.sample(1+i*20000000ull,true,i%5==1,i%10==2,i==4);
    auto report=dir+"/synthetic.log";
    bool counters=metrics.real==45 && metrics.rep==5 && metrics.gen==10 && metrics.out==60 &&
        metrics.deferred==1 && metrics.report(report.c_str(),1,"synthetic");
    log(counters ? "synthetic_monitor=ok\n" : "synthetic_monitor=fail\n");
    ok &= counters;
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
    ok &= glyphs && menu && saved && vibr && av1 && n==4800;
    log(ok ? "PASS\n" : "FAIL\n");
    close(fd);
    return ok ? 0 : 2;
}
