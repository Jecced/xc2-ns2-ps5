// SPDX-License-Identifier: GPL-3.0-or-later
// 分页只用肩键，侧栏不参与 ImGui 的焦点链。坐标均按 1080p 设计。
void draw_sidebar(const char* const* tabs) const {
    auto* pen=ImGui::GetWindowDrawList();
    const auto origin=ImGui::GetWindowPos();
    const float u=ui_scale, height=ImGui::GetWindowHeight()/u;
    auto pt=[&](float x,float y){return ImVec2(origin.x+x*u,origin.y+y*u);};
    constexpr auto accent=IM_COL32(92,230,212,255), bright=IM_COL32(237,246,255,255);
    constexpr auto muted=IM_COL32(166,187,209,255), ink=IM_COL32(15,31,49,255);
    auto label=[&](float x,float y,float size,ImU32 col,const char* text) {
        pen->AddText(ImGui::GetFont(),size*u,pt(x,y),col,text);
    };
    pen->AddRectFilled(pt(0,0),pt(254,height),IM_COL32(11,24,40,255),18*u,ImDrawFlags_RoundCornersLeft);
    pen->AddLine(pt(254,0),pt(254,height),IM_COL32(56,83,106,210),u);
    label(30,34,35,bright,tr("PS5 设置","PS5 Settings"));
    if (xc::ps5::home.paused.load()) {
        pen->AddRectFilled(pt(31,83),pt(36,99),accent,1.5f*u);
        pen->AddRectFilled(pt(40,83),pt(45,99),accent,1.5f*u);
        label(56,80,20,accent,tr("游戏已暂停","Game paused"));
    } else label(30,80,19,muted,tr("异度之刃 2","Xenoblade Chronicles 2"));
    pen->AddLine(pt(30,124),pt(224,124),IM_COL32(56,83,106,210),u);
    for (int i=0;i<6;++i) {
        const float y=182+i*74;
        const bool current=i==page;
        if (current) pen->AddRectFilled(pt(16,y-29),pt(238,y+29),accent,10*u);
        const auto color=current?ink:muted;
        auto line=[&](float x1,float y1,float x2,float y2) {
            pen->AddLine(pt(48+x1,y+y1),pt(48+x2,y+y2),color,2*u);
        };
        if (i==0) {
            for (int row=-1;row<=1;++row) {
                line(-11,row*8,11,row*8);
                pen->AddCircleFilled(pt(row==0?53:43,y+row*8),3*u,color);
            }
        } else if (i==1) {
            pen->AddRect(pt(36,y-10),pt(60,y+6),color,3*u,2*u);
            line(0,6,0,10); line(-6,10,6,10);
        } else if (i==2) {
            pen->AddRect(pt(34,y-8),pt(62,y+9),color,7*u,2*u);
            line(-9,0,-3,0); line(-6,-3,-6,3);
            pen->AddCircleFilled(pt(53,y+2),1.7f*u,color);
            pen->AddCircleFilled(pt(57,y-2),1.7f*u,color);
        } else if (i==3) {
            pen->AddCircle(pt(48,y),11*u,color,24,2*u);
            line(-5,0,5,0); line(0,-5,0,5);
        } else if (i==5) {
            pen->AddRect(pt(36,y-11),pt(60,y+11),color,3*u,2*u);
            line(-6,-11,-6,-3);line(-6,-3,6,-3);line(6,-3,6,-11);
            line(-7,10,-7,3);line(-7,3,7,3);line(7,3,7,10);
        } else {
            pen->AddCircle(pt(48,y),8*u,color,24,2*u);
            pen->AddCircleFilled(pt(48,y),3*u,color);
            for (int j=0;j<8;++j) {
                float a=j*.785398f, x=std::cos(a), dy=std::sin(a);
                line(8*x,8*dy,12*x,12*dy);
            }
        }
        label(76,y-12,24,current?ink:bright,tabs[i]);
    }
    pen->AddLine(pt(30,height-221),pt(224,height-221),IM_COL32(56,83,106,210),u);
    label(32,height-193,20,accent,"L1 / R1");
    label(120,height-193,20,muted,tr("切换页面","Tabs"));
    label(32,height-150,20,bright,"<   >");
    label(100,height-150,20,muted,tr("调整选项","Adjust"));
    label(32,height-108,22,bright,"×");
    label(100,height-107,20,muted,tr("列表 / 确认","List / OK"));
    label(32,height-65,22,bright,"○");
    label(100,height-64,20,muted,tr("返回","Back"));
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
