// SPDX-License-Identifier: GPL-3.0-or-later
// 用实机同版 ImGui 和菜单字体检查加载页，无需游戏包或 GPU。
#include "index_art.hpp"
#include <cassert>

int main(int argc,char** argv) {
    using namespace xc::loading;
    static_assert(chinese_system(0,10) && chinese_system(0,11));
    static_assert(!chinese_system(-1,11) && !chinese_system(0,1) && !chinese_system(0,0));
    static_assert(!chinese_system(0,-1));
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
    const xc::loading::View states[]={
        {"主世界",1,10,0,32000000000.,0,false,false},
        {"角色语音",4,9,4.667e9,7.554e9,4.12,false,false},
        {"追加内容",10,10,1,1,55,true,false},
        {"环境音效",2,3,1,1,90,false,true}
    };
    for (ImTextureID cover:{0,7})
    for (int h:{720,1080,1440,2160}) for (auto v:states) for (bool zh:{false,true})
    for (Step step:{Step::index,Step::startup,Step::audio,Step::buttons,Step::art,Step::shaders,Step::program,Step::graphics}) {
        v.zh=zh; v.step=step; v.stage_seconds=v.seconds;
        v.blocked=v.failed && (step==Step::program || step==Step::graphics);
        v.item=1; v.items=3;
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
    ImGui::DestroyContext();
}
