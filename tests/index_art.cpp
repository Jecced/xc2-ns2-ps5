// SPDX-License-Identifier: GPL-3.0-or-later
// 用实机同版 ImGui 和菜单字体检查加载页，无需游戏包或 GPU。
#include "index_art.hpp"
#include <cassert>

int main(int argc,char** argv) {
    assert(argc==2);
    ImGui::CreateContext();
    auto& io=ImGui::GetIO();
    io.IniFilename=io.LogFilename=nullptr;
    io.BackendFlags|=ImGuiBackendFlags_RendererHasTextures;
    auto* font=io.Fonts->AddFontFromFileTTF(argv[1],18.f);
    assert(font);
    for (char32_t c:U"异度之刃正在建立资源索引主世界追加内容角色语音环境音效背景音乐已就绪未完成，下次启动继续加载游戏0123456789%./GB")
        if (c) assert(font->IsGlyphInFont(c));
    const xc::loading::View states[]={
        {"主世界",1,10,0,32000000000.,0,false,false},
        {"角色语音",4,9,4.667e9,7.554e9,4.12,false,false},
        {"追加内容",10,10,1,1,55,true,false},
        {"环境音效",2,3,1,1,90,false,true}
    };
    for (int h:{720,1080,1440,2160}) for (const auto& v:states) {
        io.DisplaySize={float(h*16/9),float(h)};
        ImGui::NewFrame();
        xc::loading::draw(*ImGui::GetForegroundDrawList(),font,io.DisplaySize.x,io.DisplaySize.y,v);
        ImGui::Render();
        auto* data=ImGui::GetDrawData();
        assert(data->Valid && data->TotalIdxCount>0 && data->TotalVtxCount<65536);
        for (auto* list:data->CmdLists) for (auto& vertex:list->VtxBuffer)
            assert(std::isfinite(vertex.pos.x) && std::isfinite(vertex.pos.y));
        for (auto* texture:ImGui::GetPlatformIO().Textures) {
            texture->SetTexID(1);
            texture->SetStatus(ImTextureStatus_OK);
        }
    }
    ImGui::DestroyContext();
}
