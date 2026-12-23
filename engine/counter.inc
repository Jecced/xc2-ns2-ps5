// SPDX-License-Identifier: GPL-3.0-or-later
const auto& m=xc::ps5::monitor;
if (compact_hud) {
    ImGui::TextColored(gold,"实帧 %.1f   生成 %.1f   输出 %.1f FPS",m.real,m.gen,m.out);
} else {
ImGui::TextColored(gold,"Real %.1f   Gen %.1f   Rep %.1f   Out %.1f",m.real,m.gen,m.rep,m.out);
uint64_t dims=xc::ps5::render_extent.load();
if (dims) ImGui::Text("渲染 %u x %u   输出 %u x %u   %.2f Hz",unsigned(dims>>32),unsigned(dims),f.extent.width,f.extent.height,m.hz);
else ImGui::Text("输入 %u x %u   输出 %u x %u   %.2f Hz",m.source_w,m.source_h,f.extent.width,f.extent.height,m.hz);
if (show_frametime) {
    auto t=m.times.summarize();
    if (t.samples) ImGui::TextColored(muted,"实帧 %.1f ms   P95 %.1f   P99 %.1f   1%% Low %.1f",t.median_us/1000.,t.p95_us/1000.,t.p99_us/1000.,t.low_fps);
    else ImGui::TextUnformatted("实帧 --   P99 --");
    if (m.gpu_stamp) ImGui::TextColored(muted,"送显 GPU %.2f ms   插帧 GPU %.2f ms",m.present_ms,m.fg_ms);
    else ImGui::TextColored(muted,"送显 GPU %.2f ms   插帧 GPU --",m.present_ms);
    ImGui::Text("队列 %u   跳过 %u   %s",m.queued,m.deferred,m.reason);
}
if (backlog>0) ImGui::TextColored(gold,"着色器待编译 %d",backlog);
}
