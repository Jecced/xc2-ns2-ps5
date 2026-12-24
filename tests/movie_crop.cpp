// SPDX-License-Identifier: GPL-3.0-or-later
#include "../engine/movie_crop.hpp"
#include <cassert>
#include <cstdio>
#include <fstream>
#include <string>

using namespace xc::movie_crop;

// 可选输入为第 165 批四份绘制记录，不需要原始图像或游戏文件。
static void replay(const char* path, bool expected) {
    std::ifstream log(path);
    assert(log);
    Window state;
    int texture{};
    unsigned draws=0, id=0;
    for (std::string line; std::getline(log,line);) {
        unsigned rt;
        char vs[13]{}, fs[13]{};
        if (std::sscanf(line.c_str(),"draw=%*u rt=%u win=1 vs=%12s fs=%12s",&rt,vs,fs)!=3) continue;
        ++draws;
        assert(!id || id==rt);
        id=rt;
        float vp[4];
        int sc[4];
        assert(std::sscanf(line.c_str()+line.find("vp="),"vp=%f,%f,%f,%f sc=%d,%d,%d,%d",
            vp,vp+1,vp+2,vp+3,sc,sc+1,sc+2,sc+3)==8);
        if (movie_pass(vs,fs) && full_window(vp,sc)) state.draw(&texture,id,0,true,2260000000LL);
    }
    assert(draws);
    int32_t crop[]={0,0,2560,1440};
    assert(resolve(state.present(&texture,id,1,false),3840,2160,2560,1440,2560,1440,crop)==expected);
    assert(crop[2]==(expected?3840:2560) && crop[3]==(expected?2160:1440));
    std::printf("window=%u source=%dx%d\n",draws,crop[2],crop[3]);
}

int main(int argc, char** argv) {
    if (argc>1) {
        assert(argc==5);
        for (int i=1;i<5;++i) replay(argv[i],i!=1);
    }
    int a{},b{};
    Window state;
    assert(!state.present(&a,1,1,false));
    state.draw(&a,1,1,true,33000000);
    assert(state.present(&a,1,2,false));
    state.draw(&b,2,2,false,0);
    assert(state.present(&a,1,2,true));
    assert(state.present(&b,2,3,false));
    assert(!state.present(&b,2,4,false));
    state.draw(&a,1,4,true,1);
    assert(!state.present(&a,2,5,false));
    state.draw(&a,1,5,true,1);
    assert(!state.present(&b,1,6,false));
    state.draw(&a,1,6,true,1);
    assert(!state.present(&a,1,8,false));
    // 启动阶段交替命中，预载首帧，正式播放，尾帧排空，恢复场景并重显。
    Window boot;
    for (unsigned frame=0; frame<166; ++frame) {
        if (!(frame%2)) boot.draw(&a,1,frame,false,0);
        assert(!boot.present(&a,1,frame+1,false));
    }
    boot.draw(&a,1,166,true,0);
    assert(!boot.present(&a,1,167,false));
    boot.draw(&a,1,167,false,33000000);
    assert(!boot.present(&a,1,168,false));
    boot.draw(&a,1,168,true,33000000);
    assert(boot.present(&a,1,169,false));
    boot.draw(&b,2,169,false,0);
    assert(boot.present(&b,2,170,false));
    assert(!boot.present(&a,1,171,false));
    assert(!boot.present(&a,1,171,true));
    boot.draw(&b,2,171,true,0);
    assert(!boot.present(&b,2,172,false));
    assert(!movie_pass("2b6ff5a45044","be528292f3d0"));
    float vp[]={0,0,3840,2160};
    int sc[]={0,0,3840,2160};
    assert(full_window(vp,sc));
    sc[3]=1440;
    assert(!full_window(vp,sc));
    int32_t crop[]={0,0,3200,1800};
    assert(!resolve(false,3840,2160,3200,1800,0,0,crop));
    assert(!resolve(true,3200,1800,3200,1800,0,0,crop));
    assert(!resolve(true,3840,2160,2560,1440,0,0,crop));
    crop[0]=16;
    assert(!resolve(true,3840,2160,3200,1800,0,0,crop));
    crop[0]=0;
    assert(resolve(true,3840,2160,2560,1440,3200,1800,crop));
    assert(!resolve(true,3840,2160,3840,2160,3840,2160,crop));
}
