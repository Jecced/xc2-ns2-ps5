// SPDX-License-Identifier: GPL-3.0-or-later
// 在单独一页显示上次真实落盘的时间。只在进入、刷新或执行操作时读取目录。
size_t save_page{};
xc::saves::Entry save_target{};
void draw_saves(bool focus,ImVec4 aqua,ImVec4 gold) {
    using namespace xc::saves;
    auto& lib=library;
    const auto u=ui_scale;
    const auto width=ImGui::GetContentRegionAvail().x;
    if(focus) {save_page=0;lib.refresh();}
    auto stamp=[](std::time_t value) {
        std::tm t{};
        std::array<char,48> out{};
        if(::localtime_r(&value,&t))
            std::snprintf(out.data(),out.size(),"%04d-%02d-%02d   %02d:%02d:%02d",
                t.tm_year+1900,t.tm_mon+1,t.tm_mday,t.tm_hour,t.tm_min,t.tm_sec);
        return out;
    };
    ImGui::TextColored(aqua,"%s",tr("当前进度","Current progress"));
    if(lib.available) {
        ImGui::Text("%s     %.2f MiB",stamp(lib.current.modified).data(),double(lib.current.size)/1048576.);
        ImGui::TextDisabled("%s",tr("仅备份已保存的游戏进度，保留你的选项设置。","Only saved progress is backed up. Your settings stay unchanged."));
    } else {
        ImGui::TextUnformatted(tr("未找到可用存档。请先在游戏中保存，再刷新。","No available save. Save in the game first, then refresh."));
    }
    ImGui::Spacing();
    if(focus) ImGui::SetKeyboardFocusHere();
    if(lib.available) {
        if(ImGui::Button(tr("手动备份","Back up now"),{214*u,0})) {lib.backup();save_page=0;}
        ImGui::SameLine();
    }
    if(ImGui::Button(tr("刷新","Refresh"),{154*u,0})) lib.refresh();
    if(lib.available && lib.pending.id) {
        ImGui::SameLine();
        if(ImGui::Button(tr("取消恢复","Cancel restore"),{220*u,0})) lib.cancel();
    }
    const char* text=nullptr;
    bool warning=false;
    if(lib.available && lib.pending.id)
        text=tr("下次启动时恢复。如果再次保存，将取消恢复。","Restoring at next launch. A new save cancels the restore.");
    switch(lib.result) {
        case Result::saved: if(!text) text=tr("已备份当前进度","Current progress backed up");break;
        case Result::cancelled: text=tr("已取消恢复","Restore cancelled");break;
        case Result::restored: text=tr("已恢复存档","Save restored");break;
        case Result::changed: warning=true;text=tr("进度已变化，未恢复存档","Save changed. Restore skipped.");break;
        case Result::busy: warning=true;text=tr("正在保存，请稍后刷新","Saving in progress. Try again shortly.");break;
        case Result::invalid: warning=true;if(lib.available) text=tr("备份校验失败，未恢复存档","Backup verification failed. Restore skipped.");break;
        case Result::error: warning=true;text=tr("读写失败，请检查可用空间和存档","Read or write failed. Check free space and save files.");break;
        default: break;
    }
    if(text) ImGui::TextColored(warning?gold:aqua,"%s",text);
    if(!lib.available) return;
    ImGui::Spacing();ImGui::Separator();ImGui::Spacing();
    constexpr size_t rows=4;
    const auto pages=(lib.list.size()+rows-1)/rows;
    if(save_page>=pages) save_page=0;
    ImGui::TextColored(aqua,"%s   %zu",tr("备份记录","Backups"),lib.list.size());
    if(pages>1) {
        ImGui::SameLine();
        if(ImGui::Button(tr("上一页","Previous"),{148*u,0})) save_page=(save_page+pages-1)%pages;
        ImGui::SameLine();
        ImGui::Text("%zu / %zu",save_page+1,pages);
        ImGui::SameLine();
        if(ImGui::Button(tr("下一页","Next"),{148*u,0})) save_page=(save_page+1)%pages;
    }
    if(!pages) ImGui::TextDisabled("%s",tr("暂无备份","No backups yet"));
    const auto title=tr("恢复存档","Restore save");
    for(size_t i=save_page*rows;i<std::min(lib.list.size(),(save_page+1)*rows);++i) {
        auto row=lib.list[i];
        ImGui::Spacing();ImGui::Separator();ImGui::Spacing();
        ImGui::AlignTextToFramePadding();
        ImGui::Text("%s",stamp(row.modified).data());
        ImGui::SameLine(590*u);
        ImGui::TextDisabled("%s",row.automatic()?tr("恢复前自动备份","Before restore"):tr("手动备份","Manual"));
        ImGui::SameLine(806*u);
        ImGui::Text("%.2f MiB",double(row.size)/1048576.);
        ImGui::SameLine(ImGui::GetCursorPosX()+width-150*u);
        ImGui::PushID(int(i));
        const bool queued=row.id==lib.pending.id;
        ImGui::BeginDisabled(lib.pending.id!=0);
        const bool pick=ImGui::Button(queued?tr("待恢复","Queued"):tr("恢复","Restore"),{144*u,0});
        ImGui::EndDisabled();
        ImGui::PopID();
        if(pick) {save_target=row;ImGui::OpenPopup(title);}
    }
    if(ImGui::BeginPopupModal(title,nullptr,ImGuiWindowFlags_AlwaysAutoResize|ImGuiWindowFlags_NoSavedSettings)) {
        ImGui::TextColored(gold,"%s",stamp(save_target.modified).data());
        ImGui::TextUnformatted(tr("下次启动游戏时，先备份当前进度，再恢复所选存档。","On next launch, your current save will be backed up first."));
        ImGui::TextUnformatted(tr("如果之后又保存了进度，本次恢复将自动取消。","Saving again before restart cancels this restore."));
        ImGui::Separator();
        const bool back=ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight,false);
        const bool cancel=ImGui::Button(tr("取消","Cancel"),{212*u,0});
        ImGui::SetItemDefaultFocus();ImGui::SameLine();
        const bool confirm=ImGui::Button(tr("确认恢复","Confirm restore"),{260*u,0});
        if(back || cancel || confirm) {
            if(confirm && !back && !cancel) lib.schedule(save_target.id);
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}
