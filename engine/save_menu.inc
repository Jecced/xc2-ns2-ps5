// SPDX-License-Identifier: GPL-3.0-or-later
// 在单独一页显示上次真实落盘的时间。只在进入、刷新或执行操作时读取目录。
size_t save_page{};
bool save_refocus{};
enum class SaveAction { restore,erase_progress,erase_backup };
SaveAction save_action=SaveAction::restore;
xc::saves::Selection save_target{};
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
    auto title=[&] {
        if(save_action==SaveAction::erase_progress) return tr("删除当前进度","Delete current save");
        if(save_action==SaveAction::erase_backup) return tr("删除这份备份","Delete this backup");
        return tr("恢复存档","Restore save");
    };
    auto ask=[&](SaveAction action,Entry row){
        save_action=action;save_target=lib.select(row);
        ImGui::OpenPopup(title());
    };
    auto danger=[&](const char* label,float w){
        ImGui::PushStyleColor(ImGuiCol_Button,ImVec4(.40f,.16f,.19f,1.f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered,ImVec4(.56f,.2f,.21f,1.f));
        const bool pressed=ImGui::Button(label,{w*u,0});
        ImGui::PopStyleColor(2);
        return pressed;
    };
    ImGui::TextColored(aqua,"%s",tr("当前进度","Current progress"));
    if(lib.has_current()) {
        ImGui::Text("%s     %.2f MiB",stamp(lib.current.modified).data(),double(lib.current.size)/1048576.);
        ImGui::TextDisabled("%s",tr("仅备份已保存的游戏进度，保留你的选项设置。","Only saved progress is backed up. Your settings stay unchanged."));
    } else if(lib.available) {
        ImGui::TextUnformatted(tr("暂无当前进度，可从下方备份恢复。","No current save. You can restore a backup below."));
    } else {
        ImGui::TextUnformatted(tr("未找到可用存档。请先在游戏中保存，再刷新。","No available save. Save in the game first, then refresh."));
    }
    ImGui::Spacing();
    if(focus || save_refocus) {ImGui::SetKeyboardFocusHere();save_refocus=false;}
    if(lib.has_current()) {
        if(ImGui::Button(tr("手动备份","Back up now"),{214*u,0})) {lib.backup();save_page=0;}
        ImGui::SameLine();
    }
    if(ImGui::Button(tr("刷新","Refresh"),{154*u,0})) lib.refresh();
    if(lib.available && lib.pending.id) {
        ImGui::SameLine();
        if(ImGui::Button(lib.pending.deleting()?tr("取消删除","Cancel deletion"):tr("取消恢复","Cancel restore"),{245*u,0})) {
            lib.cancel();
            save_refocus=true;
        }
    } else if(lib.has_current()) {
        ImGui::SameLine(ImGui::GetCursorPosX()+width-298*u);
        if(danger(tr("删除当前进度","Delete current save"),292)) ask(SaveAction::erase_progress,lib.current);
    }
    const char* text=nullptr;
    bool warning=false;
    if(lib.available && lib.pending.id)
        text=lib.pending.deleting()?tr("下次启动时备份并删除当前进度。再次保存会取消删除。","Backup and deletion scheduled for next launch. Saving again cancels deletion."):
            tr("下次启动时恢复。如果再次保存，将取消恢复。","Restoring at next launch. A new save cancels the restore.");
    switch(lib.result) {
        case Result::saved: if(!text) text=tr("已备份当前进度","Current progress backed up");break;
        case Result::cancelled: text=tr("已取消操作","Action cancelled");break;
        case Result::deleted: text=tr("已删除当前进度，可从自动备份恢复","Current save deleted. Restore it from the automatic backup.");break;
        case Result::removed: text=tr("已删除所选备份","Selected backup deleted");break;
        case Result::restored: text=tr("已恢复存档","Save restored");break;
        case Result::changed: warning=true;text=tr("存档已变化，操作已取消","Save changed. Action cancelled.");break;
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
    for(size_t i=save_page*rows;i<std::min(lib.list.size(),(save_page+1)*rows);++i) {
        auto row=lib.list[i];
        ImGui::Spacing();ImGui::Separator();ImGui::Spacing();
        ImGui::AlignTextToFramePadding();
        ImGui::Text("%s",stamp(row.modified).data());
        ImGui::SameLine(390*u);
        ImGui::TextDisabled("%s",row.automatic()?tr("自动备份","Automatic"):tr("手动备份","Manual"));
        ImGui::SameLine(650*u);
        ImGui::Text("%.2f MiB",double(row.size)/1048576.);
        ImGui::SameLine(ImGui::GetCursorPosX()+width-310*u);
        ImGui::PushID(int(i));
        const bool queued=row.id==lib.pending.id;
        ImGui::BeginDisabled(lib.pending.id!=0);
        const bool pick=ImGui::Button(queued?tr("待恢复","Queued"):tr("恢复","Restore"),{144*u,0});
        ImGui::SameLine();
        const bool erase=danger(tr("删除","Delete"),144);
        ImGui::EndDisabled();
        ImGui::PopID();
        if(pick) ask(SaveAction::restore,row);
        if(erase) ask(SaveAction::erase_backup,row);
    }
    const auto screen=ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowPos({screen.x*.5f,screen.y*.5f},ImGuiCond_Always,{.5f,.5f});
    if(ImGui::BeginPopupModal(title(),nullptr,ImGuiWindowFlags_AlwaysAutoResize|ImGuiWindowFlags_NoSavedSettings)) {
        ImGui::TextColored(gold,"%s     %.2f MiB",stamp(save_target.row.modified).data(),double(save_target.row.size)/1048576.);
        if(save_action==SaveAction::erase_progress) {
            ImGui::TextUnformatted(tr("下次启动时，先自动备份，再删除当前进度。","Next launch will back up and delete your current save."));
            ImGui::TextUnformatted(tr("再次保存或备份失败时不会删除。选项设置保留。","Saving again or a failed backup cancels deletion. Settings stay intact."));
        } else if(save_action==SaveAction::erase_backup) {
            ImGui::TextUnformatted(tr("立即永久删除所选备份，不影响当前进度。","Permanently delete this backup now. Your current save is unaffected."));
            if(!lib.has_current() && lib.list.size()==1)
                ImGui::TextColored(gold,"%s",tr("这是最后一份备份，删除后将无法恢复。","This is your last backup. It cannot be recovered."));
        } else {
            ImGui::TextUnformatted(lib.has_current()?tr("下次启动游戏时，先备份当前进度，再恢复所选存档。","On next launch, your current save will be backed up first."):
                tr("下次启动游戏时恢复所选存档。","Restore this save on the next launch."));
            ImGui::TextUnformatted(tr("如果之后又保存了进度，本次恢复将自动取消。","Saving again before restart cancels this restore."));
        }
        ImGui::Separator();
        const bool back=ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight,false);
        const bool cancel=ImGui::Button(tr("取消","Cancel"),{212*u,0});
        ImGui::SetItemDefaultFocus();ImGui::SameLine();
        const bool confirm=save_action==SaveAction::restore?ImGui::Button(tr("确认恢复","Confirm restore"),{260*u,0}):
            danger(tr("确认删除","Confirm deletion"),260);
        if(back || cancel || confirm) {
            if(confirm && !back && !cancel) {
                if(save_action==SaveAction::erase_progress) lib.schedule_delete(save_target);
                else if(save_action==SaveAction::erase_backup) lib.remove_backup(save_target);
                else lib.schedule(save_target.row.id);
                save_refocus=true;
            }
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}
