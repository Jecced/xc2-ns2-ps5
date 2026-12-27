// SPDX-License-Identifier: GPL-3.0-or-later
// 顶栏只显示当前页，L1 / R1 直接切换，不占用内容区的手柄焦点。
void draw_tabs(const char* const (&tabs)[6]) const {
    auto* pen=ImGui::GetWindowDrawList();
    const auto a=ImGui::GetWindowPos();
    const float u=ui_scale,w=ImGui::GetWindowWidth();
    const auto ink=IM_COL32(11,24,40,255),accent=IM_COL32(92,230,212,255);
    pen->AddRectFilled(a,{a.x+w,a.y+72*u},ink,18*u,ImDrawFlags_RoundCornersTop);
    auto centered=[&](float x,float size,ImU32 color,const char* label) {
        const float width=ImGui::GetFont()->CalcTextSizeA(size,1e6f,0,label).x;
        pen->AddText(ImGui::GetFont(),size,{x-width*.5f,a.y+36*u-size*.5f},color,label);
    };
    for(int side=0;side<2;++side) {
        const float x=a.x+(side?w-49*u:49*u);
        pen->AddRect({x-25*u,a.y+21*u},{x+25*u,a.y+51*u},IM_COL32(137,170,194,255),7*u,1.5f*u);
        centered(x,19*u,IM_COL32(215,232,248,255),side?"R1":"L1");
    }
    const float step=(w-184*u)/6.f;
    for(int i=0;i<6;++i) {
        const float x=a.x+92*u+step*i;
        if(page==i) {
            pen->AddRectFilled({x+3*u,a.y+10*u},{x+step-3*u,a.y+62*u},IM_COL32(25,63,79,255),9*u);
            pen->AddRectFilled({x+20*u,a.y+68*u},{x+step-20*u,a.y+72*u},accent,2*u);
        }
        centered(x+step*.5f,24*u,i==page?accent:IM_COL32(190,207,224,255),tabs[i]);
    }
    ImGui::SetCursorPosY(84*u);
}
void draw_hints(const char* notice,bool pending) const {
    auto* pen=ImGui::GetWindowDrawList();
    const auto a=ImGui::GetWindowPos();
    const float u=ui_scale,w=ImGui::GetWindowWidth(),bottom=a.y+ImGui::GetWindowHeight();
    const auto accent=IM_COL32(92,230,212,255),muted=IM_COL32(175,200,222,255);
    pen->AddRectFilled({a.x,bottom-54*u},{a.x+w,bottom},IM_COL32(11,24,40,255),18*u,ImDrawFlags_RoundCornersBottom);
    auto label=[&](float x,ImU32 color,const char* text) {
        pen->AddText(ImGui::GetFont(),20*u,{a.x+x*u,bottom-37*u},color,text);
    };
    const bool paused=xc::ps5::home.paused.load();
    if(paused) for(float x:{34.f,43.f})
        pen->AddRectFilled({a.x+x*u,bottom-35*u},{a.x+(x+5)*u,bottom-19*u},accent,1.5f*u);
    label(paused?60:34,accent,paused?tr("游戏已暂停","Game paused"):tr("PS5 设置","PS5 Settings"));
    label(232,pending?IM_COL32(255,215,130,255):muted,notice);
    if(page!=5 && !status_msg.empty()) label(436,muted,status_msg.c_str());
    const float right=w/u;
    label(right-480,accent,"<  >");label(right-430,muted,tr("调整选项","Adjust"));
    label(right-284,accent,"×");label(right-258,muted,tr("列表 / 确认","List / OK"));
    label(right-121,accent,"○");label(right-93,muted,tr("返回","Back"));
}
void group_title(const char* name,const char* note=nullptr) {
    ImGui::Spacing();
    ImGui::TextColored({.40f,.89f,.83f,1.f},"%s",name);
    if (note) {
        const float width=ImGui::CalcTextSize(note).x;
        ImGui::SameLine(ImGui::GetWindowWidth()-34*ui_scale-width);
        ImGui::TextDisabled("%s",note);
    }
    ImGui::Separator();
}

// 短选项直接并排显示，移动焦点不写配置。长列表保留左右快调和确认展开。
template<int N>
bool choices(const char* label,int* current,const char* const (&names)[N],bool focus=false) {
    static_assert(N>=2);
    const int original=(*current>=0 && *current<N)?*current:0;
    int selected=original;
    if constexpr (N<=3) {
        const float x=ImGui::GetCursorPosX();
        const float offset=std::max(260.f*ui_scale,ImGui::CalcTextSize(label).x+20.f*ui_scale);
        const float step=(ImGui::GetContentRegionAvail().x-offset)/N;
        ImGui::AlignTextToFramePadding();
        ImGui::TextDisabled("%s",label);
        for(int i=0;i<N;++i) {
            ImGui::SameLine(x+offset+i*step);
            if(focus && i==original) ImGui::SetKeyboardFocusHere();
            const auto key=std::string(names[i])+"###"+label+"-"+std::to_string(i);
            if(ImGui::RadioButton(key.c_str(),i==original)) selected=i;
        }
        if(selected==original) return false;
        *current=selected;
        return true;
    }
    const auto id=std::string("##")+label;
    if (focus) ImGui::SetKeyboardFocusHere();
    const float u=ui_scale;
    ImGui::PushStyleColor(ImGuiCol_Button,ImGui::GetStyleColorVec4(ImGuiCol_FrameBg));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered,ImVec4(.11f,.32f,.41f,1.f));
    const bool open=ImGui::Button(id.c_str(),{-1,44*u});
    ImGui::PopStyleColor(2);
    const auto a=ImGui::GetItemRectMin(), b=ImGui::GetItemRectMax();
    const bool focused=ImGui::IsItemFocused();
    if (open) ImGui::OpenPopup(label);
    if (focused && !ImGui::IsPopupOpen(nullptr,ImGuiPopupFlags_AnyPopup) &&
        !ImGui::IsKeyDown(ImGuiKey_GamepadDpadUp) && !ImGui::IsKeyDown(ImGuiKey_GamepadDpadDown)) {
        const int dir=int(ImGui::IsKeyPressed(ImGuiKey_GamepadDpadRight,false))-
                      int(ImGui::IsKeyPressed(ImGuiKey_GamepadDpadLeft,false));
        selected=(original+dir+N)%N;
    }
    auto* pen=ImGui::GetWindowDrawList();
    const float cy=(a.y+b.y)*.5f, y=cy-ImGui::GetFontSize()*.5f;
    const auto text=ImGui::GetColorU32(ImGuiCol_Text);
    const auto accent=ImGui::GetColorU32(ImGuiCol_CheckMark);
    pen->AddText({a.x+16*u,y},text,label);
    const char* value=names[original];
    pen->AddText({b.x-242*u-ImGui::CalcTextSize(value).x*.5f,y},accent,value);
    if (focused) {
        for (int side : {-1,1}) {
            const float x=b.x-(242-218*side)*u;
            pen->AddLine({x-6*side*u,cy-7*u},{x,cy},text,2*u);
            pen->AddLine({x,cy},{x-6*side*u,cy+7*u},text,2*u);
        }
    }
    const auto screen=ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowPos({screen.x*.5f,screen.y*.5f},ImGuiCond_Always,{.5f,.5f});
    ImGui::SetNextWindowSize({580*u,0},ImGuiCond_Always);
    if (ImGui::BeginPopupModal(label,nullptr,ImGuiWindowFlags_AlwaysAutoResize |
            ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoSavedSettings)) {
        ImGui::TextColored({.40f,.89f,.83f,1.f},"%s",label);
        ImGui::Separator();
        const bool back=ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight,false);
        for (int i=0;i<N;++i) {
            if (ImGui::Selectable(names[i],i==original,0,{0,32*u}) && !back) selected=i;
            if (i==original) ImGui::SetItemDefaultFocus();
        }
        if (back) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    if (selected==original) return false;
    *current=selected;
    return true;
}
bool percent(const char* label,int* value) {
    const auto x=ImGui::GetCursorPosX();
    ImGui::AlignTextToFramePadding();
    ImGui::TextDisabled("%s",label);
    ImGui::SameLine(x+230*ui_scale);
    ImGui::SetNextItemWidth(-1);
    const auto id=std::string("##")+label;
    return ImGui::SliderInt(id.c_str(),value,0,100,"%d%%");
}
