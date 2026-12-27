// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <imgui.h>
#include "setup_text.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace xc::loading {
struct View {
    const char* label;
    unsigned number,count;
    double done,total,seconds;
    bool complete,failed;
    Step step=Step::index;
    bool zh=false;
    unsigned item{},items{};
    double stage_seconds{};
    bool blocked=false;
    bool paired=false;
    unsigned graphics=0;
    uint8_t blackout=0;
    uint8_t cover_alpha=255;
    bool compact=false;
    double eta{};
};

inline double remaining(double elapsed,double start,double current) {
    if(elapsed<2 || current<=start || current>=1 || current-start<.001) return 0;
    return std::ceil((1-current)*elapsed/(current-start));
}

inline bool compact_load(const View& v) {
    return v.compact && !v.failed && !v.blocked;
}

// 复用原先的完成停留时间。按单调时钟计算透明度，在 30、60 和 120 Hz 下时长相同。
inline constexpr int fade_ms=320;
inline constexpr uint8_t fade_alpha(int64_t us) {
    if(us<=0) return 0;
    if(us>=fade_ms*1000) return 255;
    const double t=double(us)/(fade_ms*1000);
    return uint8_t(std::clamp(int(255*t*t*(3-2*t)+.5),1,254));
}

// 首启先显示云海，图片就绪后原地淡入。热启动直接显示本地封面。
inline void draw(ImDrawList& d,ImFont* font,float width,float height,const View& v,ImTextureID cover=0) {
    using C=ImU32;
    if(v.blackout==255) {
        // 交接帧只提交全屏黑色，不再引用随即要回收的封面。
        d.AddRectFilled({0,0},{width,height},IM_COL32(0,0,0,255));
        return;
    }
    const float s=std::min(width/1920.f,height/1080.f);
    const float t=static_cast<float>(v.seconds);
    const auto pt=[&](float x,float y){return ImVec2(width*.5f+(x-960)*s,height*.5f+(y-540)*s);};
    auto rect=[&](float x,float y,float a,float b,C c){d.AddRectFilled(pt(x,y),pt(a,b),c);};
    auto grad=[&](float y,float h,C a,C b){
        d.AddRectFilledMultiColor(pt(-5,y),pt(1925,h),a,a,b,b);
    };
    auto line=[&](float x,float y,float a,float b,C c,float w=1.5f){
        d.AddLine(pt(x,y),pt(a,b),c,std::max(1.f,w*s));
    };
    auto tri=[&](float x,float y,float a,float b,float u,float z,C c){
        d.AddTriangleFilled(pt(x,y),pt(a,b),pt(u,z),c);
    };
    auto dot=[&](float x,float y,float r,C c,int n=16){d.AddCircleFilled(pt(x,y),s*r,c,n);};
    auto star=[&](float x,float y,float r,C c){
        tri(x,y-r,x-r*.17f,y,x+r*.17f,y,c); tri(x,y+r,x-r*.17f,y,x+r*.17f,y,c);
        tri(x-r*.7f,y,x,y-r*.18f,x,y+r*.18f,c); tri(x+r*.7f,y,x,y-r*.18f,x,y+r*.18f,c);
    };
    auto text=[&](float x,float y,float h,C c,const char* m,bool right=false){
        auto at=pt(x,y);
        if (right) at.x-=font->CalcTextSizeA(s*h,1e6f,0,m).x;
        d.AddText(font,s*h,at,c,m);
    };
    unsigned seed=4038;
    auto rand01=[&](){seed=1664525u*seed+1013904223u;return (seed>>8)/16777216.f;};
    constexpr C gold=IM_COL32(255,215,145,255),white=IM_COL32(245,249,245,255);
    d.AddRectFilled({0,0},{width,height},IM_COL32(6,20,36,255));
    if (!cover || v.cover_alpha<255) {
        grad(-2,360,IM_COL32(7,21,49,255),IM_COL32(42,104,144,255));
        grad(359,570,IM_COL32(42,104,144,255),IM_COL32(247,165,127,255));
        grad(569,1082,IM_COL32(247,165,127,255),IM_COL32(7,20,36,255));
        for (int i=0;i<175;i++) {
            float x=rand01()*1920,y=rand01()*380,r=rand01();
            int a=int((.58f+.35f*std::sin(t*.9f+i))*180);
            dot(x,y,1+r*1.3f,IM_COL32(216,247,255,a),6);
            if (i%16==0) star(x,y,5+5*r,IM_COL32(255,235,195,a));
        }
        // 天体光晕和星轨。
        const float sun=1245;
        for (int i=22;i>=0;--i) dot(sun,393,157+i*13,IM_COL32(255,177,106,7),96);
        dot(sun,393,154,IM_COL32(255,233,177,255),96);
        for (float r:{192.f,306.f}) d.AddCircle(pt(sun,393),r*s,IM_COL32(255,238,187,86),128,1.3f*s);
        star(sun,87,16,gold);
        star(sun-192,393,9,gold);
        for (int i=0;i<26;++i) {
            float x=std::fmod(rand01()*2400+t*(2+i%4),2400.f)-380;
            float y=315+rand01()*230,w=40+rand01()*330;
            tri(x,y,x+w,y-2,x+w*.35f,y-2-rand01()*7,IM_COL32(255,203,160,79));
        }
        // 远峰与多层云海。
        auto mountain=[&](float x,float y,float w,C c) {
            tri(x-w,y+260,x,y,x+w*.72f,y+260,c);
            tri(x-.6f*w,y+225,x-.38f*w,y+61,x+.1f*w,y+220,c);
            tri(x,y,x+w*.15f,y+120,x+w*.09f,y+95,IM_COL32(255,210,153,73));
        };
        for(int i=0;i<17;i++) mountain(i*128,444+rand01()*95,126+rand01()*130,IM_COL32(135,123,143,255));
        auto clouds=[&](float y,float amp,C c,float drift) {
            for(int i=-2;i<27;++i) {
                float x=i*84+drift*std::sin(t*.07f+i*.29f);
                float top=y+std::sin(i*.7f)*amp-rand01()*amp;
                d.AddEllipseFilled(pt(x,top),ImVec2((84+rand01()*60)*s,(29+rand01()*30)*s),c,0,24);
                rect(x-48,top,x+48,y+amp+100,c);
            }
        };
        clouds(588,18,IM_COL32(238,180,156,255),18);
        clouds(630,32,IM_COL32(198,154,159,255),22);
        clouds(690,49,IM_COL32(116,125,155,255),24);
        auto island=[&](float x,float y,float w,C c,C side){
            float h=w*.54f;
            tri(x-w*.55f,y,x+w*.48f,y,x-w*.04f,y+h,c);
            for (int j=0;j<21;j++) {
                float u=(j-10)*.045f;
                float top=y-w*(.02f+rand01()*.045f);
                float tip=y+h*(1-std::abs(u)*1.8f)*(.55f+rand01()*.8f);
                tri(x+(u-.07f)*w,top,x+(u+.05f)*w,top+3,x+u*w,tip,j%4==0?side:c);
                line(x+(u-.07f)*w,top,x+(u+.05f)*w,top+3,IM_COL32(250,198,124,165),1.6f);
            }
            for (int j=0;j<14;j++) {
                float a=x+(rand01()-.5f)*w*.77f,b=y-w*(.06f+rand01()*.17f);
                tri(a-w*.025f,y,a,b,a+w*.025f,y,c);
            }
        };
        island(814,433+std::sin(.3f*t)*3,137,IM_COL32(64,83,115,255),IM_COL32(80,90,120,255));
        island(284,359+std::sin(.24f*t)*5,311,IM_COL32(33,67,97,255),IM_COL32(42,78,105,255));
        island(541,324+std::sin(.38f*t)*4,77,IM_COL32(43,83,114,255),IM_COL32(64,94,123,255));
        // 右侧岛屿上的拱门、石柱与瀑布。
        const C rock=IM_COL32(17,48,70,255),shade=IM_COL32(13,36,60,255);
        const float y=471+4*std::sin(.25f*t);
        for(int i=0;i<8;i++) {
            float a=1424+36*i,b=y-45-std::abs(3-i)*17-rand01()*30;
            rect(a,b,a+17,y,rock);
            rect(a-3,b,a+21,b+6,rock);
            line(a,b,a,y-34,IM_COL32(244,178,109,170),2);
        }
        for (int i=0;i<2;++i) {
            float a=1512+i*118;
            rect(a,y-154,a+25,y,rock);
            rect(a-6,y-162,a+31,y-146,rock);
            rect(a-3,y-136,a+28,y-131,rock);
            line(a,y-143,a,y-35,gold,2);
        }
        d.PathArcTo(pt(1583,y-157),59*s,3.141593f,6.283186f,48);
        d.PathStroke(rock,22*s);
        star(1583,y-157,20,gold);
        island(1561,y,454,rock,shade);
        for (int i=0;i<9;i++) {
            float a=1452+i*2.7f;
            float p=y-7+(i%3)*3,q=p+203+35*std::sin(i+t);
            d.AddRectFilledMultiColor(pt(a,p),pt(a+2.9f,q),IM_COL32(118,222,216,118),
                IM_COL32(118,222,216,118),0,0);
        }
        for (int i=0;i<8;i++) {
            float x=939+i*30+t*2,h=345-i*13+17*std::sin(i*1.5f),a=6+rand01()*6;
            float flap=std::sin(t*1.5f+i)*4;
            line(x-a,h-4-flap,x,h,rock,2); line(x,h,x+a,h-5-flap,rock,2);
        }
        clouds(762,45,IM_COL32(60,92,124,255),27);
        clouds(816,55,IM_COL32(29,61,90,255),29);
        grad(520,808,IM_COL32(7,23,42,0),IM_COL32(7,23,42,236));
        grad(807,1082,IM_COL32(7,23,42,250),IM_COL32(4,14,30,255));
        // 标题和进度共用安全区，两端留出电视过扫描余量。
        // 随封面一起过渡，进度始终在右下角，不因换图跳位。
        star(151,113,24,gold);
        line(174,113,205,113,gold);
        text(225,91,39,white,v.zh?"异度之刃 2":"Xenoblade Chronicles 2");
    }
    if (cover && v.cover_alpha) {
        d.AddImage(cover,pt(0,0),pt(1920,1080),{0,0},{1,1},IM_COL32(255,255,255,v.cover_alpha));
        // 标题已在右上角。仅压暗右下角云层，留出左侧角色和远景。
        for (int i=0;i<24;i++) {
            auto tint=[&](int k) {
                const float f=std::min(1.f,k/18.f);
                return IM_COL32(4,21,42,int(222*f*f*(3-2*f)*(v.cover_alpha/255.f)));
            };
            const float y=552+i*22.f;
            const auto a=tint(i),b=tint(i+1);
            d.AddRectFilledMultiColor(pt(734,y),pt(1122,y+22),0,a,b,0);
            d.AddRectFilledMultiColor(pt(1122,y),pt(1920,y+22),a,a,b,b);
        }
    }
    if(compact_load(v)) {
        // 日常启动只有一行状态与流动光带。没有可靠总耗时，避免显示虚假百分比。
        constexpr float left=1352,right=1776,y=910;
        text(right,843,35,white,v.zh?"正在加载游戏":"Loading game",true);
        rect(left,y-1,right,y+2,IM_COL32(147,204,217,96));
        const float pulse=.5f-.5f*std::cos(t*3.1f);
        const float center=left+60+(right-left-120)*pulse;
        const C glow=IM_COL32(128,233,238,240);
        d.AddRectFilledMultiColor(pt(center-60,y-1),pt(center,y+2),0,glow,glow,0);
        d.AddRectFilledMultiColor(pt(center,y-1),pt(center+60,y+2),glow,0,0,glow);
        dot(center,y,13,IM_COL32(255,215,145,32));
        star(center,y,11+2*std::sin(t*4),gold);
        if(v.blackout) d.AddRectFilled({0,0},{width,height},IM_COL32(0,0,0,v.blackout));
        return;
    }
    const double local=std::clamp(v.done/std::max(1.,v.total),0.,1.);
    const double shaders=v.paired?std::min(v.graphics,100u)*.01:0.;
    float fraction=v.complete?1.f:float(std::clamp((v.number-1.+local+shaders)/std::max(1u,v.count),0.,.9999));
    const char* state=v.blocked?(v.zh?"无法启动游戏":"Unable to start the game"):
        v.failed?(v.zh?"继续加载游戏":"Continuing without some caches"):
        v.paired && !v.complete?(v.zh?"正在准备程序和着色器":"Preparing game code and shaders"):
        stage_title(v.complete?Step::count:v.step,v.zh);
    const float left=1024.f,right=1776.f;
    auto fit=[&](const char* str,float size,float available) {
        return size*std::min(1.f,(available*s)/std::max(1.f,font->CalcTextSizeA(s*size,1e6f,0,str).x));
    };
    text(left,782,fit(state,40,right-left-158),white,state);
    char str[128];
    std::snprintf(str,sizeof str,"%u%%",unsigned(fraction*100));
    if (!v.failed) text(right,765,56,gold,str,true);
    rect(left,864,right,869,IM_COL32(144,181,198,150));
    float edge=left+(right-left)*fraction;
    if (edge>left) {
        d.AddRectFilledMultiColor(pt(left,864),pt(edge,869),IM_COL32(81,209,211,255),
            gold,gold,IM_COL32(81,209,211,255));
    }
    dot(edge,866,14,IM_COL32(255,216,129,46));
    star(edge,866,16+2*std::sin(3*t),gold);
    std::snprintf(str,sizeof str,v.zh?"步骤 %u / %u    %s":"Step %u of %u    %s",
        v.number,v.count,v.step==Step::index?index_label(v.label,v.zh):(v.zh?"正在处理本地资源":"Processing local files"));
    if(v.paired) std::snprintf(str,sizeof str,v.zh?"程序 %u%%    着色器 %u%%":"Code %u%%    Shaders %u%%",
        v.item,v.graphics);
    const bool counted=(v.step==Step::forecast || v.step==Step::parts || v.step==Step::pipelines) && v.items;
    if(counted) std::snprintf(str,sizeof str,v.zh?"本步进度   %u / %u":"This step   %u / %u",v.item,v.items);
    const char* detail=v.blocked?(v.zh?"请检查游戏版本、可用空间和启动日志":"Check the game version, free space and startup log"):
        v.failed?(v.zh?"部分缓存未完成，下次启动重试":"Some caches will be retried on the next launch"):
        v.complete?(v.zh?"正在加载游戏":"Loading game"):str;
    text(left,901,fit(detail,29,right-left-240),IM_COL32(200,229,242,255),detail);
    if (v.complete || v.failed || v.paired)
        std::snprintf(str,sizeof str,v.zh?"用时 %.1f 秒":"Elapsed %.1f s",v.seconds);
    else if(counted && v.eta>0)
        std::snprintf(str,sizeof str,v.zh?"本步还需约 %.0f 秒":"About %.0f s left in step",v.eta);
    else if(counted)
        std::snprintf(str,sizeof str,v.zh?"已用 %.0f 秒":"Elapsed %.0f s",v.stage_seconds);
    else if (v.step==Step::program || v.step==Step::graphics)
        std::snprintf(str,sizeof str,v.zh?"本步 %u%%    已用 %.0f 秒":"Step %u%%    Elapsed %.0f s",v.item,v.stage_seconds);
    else if (v.step==Step::index && v.stage_seconds>=2 && v.done>0 && v.done<v.total)
        std::snprintf(str,sizeof str,v.zh?"%.2f / %.2f GB    本步还需约 %.0f 秒":"%.2f / %.2f GB    About %.0f s left in step",
            v.done/1e9,v.total/1e9,std::ceil((v.total-v.done)*v.stage_seconds/v.done));
    else if (v.step==Step::index)
        std::snprintf(str,sizeof str,"%.2f / %.2f GB",v.done/1e9,v.total/1e9);
    else
        std::snprintf(str,sizeof str,v.zh?"%u / %u    已用 %.0f 秒":"%u / %u    Elapsed %.0f s",v.item,v.items,v.stage_seconds);
    text(right,901,fit(str,29,212),IM_COL32(200,229,242,255),str,true);
    if(v.blackout) d.AddRectFilled({0,0},{width,height},IM_COL32(0,0,0,v.blackout));
}
}
