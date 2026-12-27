// SPDX-License-Identifier: GPL-3.0-or-later
// 用实机同版 ImGui 和菜单字体检查加载页，无需游戏包或 GPU。
#include "index_art.hpp"
#include <cassert>

int main(int argc,char** argv) {
    using namespace xc::loading;
    static_assert(chinese_system(0,10) && chinese_system(0,11));
    static_assert(!chinese_system(-1,11) && !chinese_system(0,1) && !chinese_system(0,0));
    static_assert(!chinese_system(0,-1));
    static_assert(fade_alpha(-1)==0 && fade_alpha(0)==0 && fade_alpha(160000)==128);
    static_assert(fade_alpha(319999)==254 && fade_alpha(320000)==255 && fade_alpha(500000)==255);
    for(int hz:{24,30,60,120}) {
        int last=0;
        for(int frame=0;frame<=hz;++frame) {
            int us=frame*1000000/hz;
            int alpha=fade_alpha(us);
            assert(last<=alpha && (alpha==255)==(us>=fade_ms*1000));
            last=alpha;
        }
    }
    assert(remaining(1,0,.2)==0 && remaining(10,.25,.5)==20 && remaining(1,1,1)==0);
    assert(argc==2);
    ImGui::CreateContext();
    auto& io=ImGui::GetIO();
    io.IniFilename=io.LogFilename=nullptr;
    io.BackendFlags|=ImGuiBackendFlags_RendererHasTextures;
    auto* font=io.Fonts->AddFontFromFileTTF(argv[1],18.f);
    assert(font);
    for (char32_t c:U"生成图标和背景整理着色器组合异度之刃正在建立资源索引主世界追加内容角色语音环境音效背景音乐已就绪未完成，下次启动继续加载游戏0123456789%./GB准备启动缓存频识别按键图标本步还需约秒骤处理地部分重试用时无法启动游戏请检查游戏版本、可用空间和启动日志程序")
        if (c && !font->IsGlyphInFont(c)) {
            std::fprintf(stderr,"missing glyph U+%04X\n",unsigned(c));
            return 1;
        }
    View hot{};
    hot.compact=true;
    assert(compact_load(hot));
    hot.failed=true;
    assert(!compact_load(hot));
    hot.failed=false;
    hot.blocked=true;
    assert(!compact_load(hot));
    const xc::loading::View states[]={
        {"主世界",1,10,0,32000000000.,0,false,false},
        {"角色语音",4,9,4.667e9,7.554e9,4.12,false,false},
        {"追加内容",10,10,1,1,55,true,false},
        {"环境音效",2,3,1,1,90,false,true}
    };
    for (bool compact:{true,false}) for (ImTextureID cover:{0,7})
    for (int h:{720,1080,1440,2160}) for (auto v:states) for (bool zh:{false,true})
    for (Step step:{Step::index,Step::startup,Step::audio,Step::buttons,Step::art,Step::shaders,Step::program,Step::graphics,Step::parts,Step::forecast,Step::pipelines}) {
        v.compact=compact; v.zh=zh; v.step=step; v.stage_seconds=v.seconds;
        v.blocked=v.failed && (step==Step::program || step==Step::graphics);
        v.item=4242; v.items=10937; v.eta=h==720?0:152;
        v.paired=step==Step::program && h!=1080;
        if(v.paired) {v.number=1; v.count=7; v.graphics=100; v.item=83; v.items=100;}
        io.DisplaySize={float(h*16/9),float(h)};
        ImGui::NewFrame();
        xc::loading::draw(*ImGui::GetForegroundDrawList(),font,io.DisplaySize.x,io.DisplaySize.y,v,cover);
        ImGui::Render();
        auto* data=ImGui::GetDrawData();
        assert(data->Valid && data->TotalIdxCount>0 && data->TotalVtxCount<65536);
        for (auto* list:data->CmdLists) for (auto& vertex:list->VtxBuffer)
            assert(std::isfinite(vertex.pos.x) && std::isfinite(vertex.pos.y));
        for (auto* texture:ImGui::GetPlatformIO().Textures) {
            texture->SetTexID(1);
            texture->SetStatus(ImTextureStatus_OK);
        }
        unsigned images=0;
        for(auto* list:data->CmdLists) for(auto& cmd:list->CmdBuffer) {
            if(!cmd.ElemCount || cmd.GetTexID()!=7) continue;
            assert(cmd.ElemCount==6);
            const auto& corner=list->VtxBuffer[list->IdxBuffer[cmd.IdxOffset]+cmd.VtxOffset];
            assert(std::abs(corner.pos.x)<.001f && std::abs(corner.pos.y)<.001f);
            ++images;
        }
        assert(images==unsigned(cover!=0));
    }
    // 首次生成完成后只淡入一层封面，透明度为 0 时不采样。
    for(int h:{720,1080,1440,2160}) for(unsigned alpha:{0u,1u,128u,254u,255u}) {
        io.DisplaySize={float(h*16/9),float(h)};
        ImGui::NewFrame();
        auto v=states[0];
        v.cover_alpha=uint8_t(alpha);
        v.paired=true; v.number=2; v.count=7; v.graphics=42; v.step=Step::program;
        draw(*ImGui::GetForegroundDrawList(),font,io.DisplaySize.x,io.DisplaySize.y,v,7);
        ImGui::Render();
        const auto* data=ImGui::GetDrawData();
        assert(data->Valid && data->TotalVtxCount<65536);
        unsigned images=0;
        for(auto* list:data->CmdLists) for(auto& cmd:list->CmdBuffer) {
            if(!cmd.ElemCount || cmd.GetTexID()!=7) continue;
            assert(cmd.ElemCount==6);
            const auto corner=list->VtxBuffer[list->IdxBuffer[cmd.IdxOffset]+cmd.VtxOffset];
            assert(corner.col==IM_COL32(255,255,255,alpha));
            ++images;
        }
        assert(images==unsigned(alpha>0));
    }
    // 渐变的最后一次绘制覆盖整个输出，包括非 16:9 两侧，不提交背景纹理。
    for(int h:{720,1080,1440,2160}) for(ImTextureID cover:{0,7}) {
        io.DisplaySize={float(h*2),float(h)};
        ImGui::NewFrame();
        auto v=states[2];
        v.blackout=255;
        draw(*ImGui::GetForegroundDrawList(),font,io.DisplaySize.x,io.DisplaySize.y,v,cover);
        ImGui::Render();
        const auto* data=ImGui::GetDrawData();
        assert(data->Valid && data->TotalIdxCount==6 && data->TotalVtxCount==4);
        const auto& buf=data->CmdLists[0]->VtxBuffer;
        for(const auto& vert:buf) assert(vert.col==IM_COL32(0,0,0,255));
        assert(buf[0].pos.x==0 && buf[0].pos.y==0);
        assert(buf[2].pos.x==io.DisplaySize.x && buf[2].pos.y==io.DisplaySize.y);
        assert(data->CmdLists[0]->CmdBuffer[0].GetTexID()!=7);
    }
    ImGui::DestroyContext();
}
