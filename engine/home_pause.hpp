// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <atomic>
#include <chrono>
#include <cstdint>
#include <thread>

namespace xc::ps5 {
enum class PauseReason { playing, settings, desktop };
// 关闭后台暂停只影响单独回桌面的行为。设置打开时切回桌面仍要停住，且不接收菜单输入。
constexpr PauseReason pause_reason(bool settings,bool away,bool pause_on_home) {
    if(away && (settings || pause_on_home)) return PauseReason::desktop;
    return settings ? PauseReason::settings : PauseReason::playing;
}
inline std::atomic<uint64_t> menu_draws{},menu_changes{};
// 只从主线程的帧边界写入。音频和视频线程不依赖渲染事件来恢复。
struct HomeClock {
    std::atomic<uint64_t> seq{}, frozen_at{}, removed{};
    std::atomic<bool> paused{};
    bool stalled(uint64_t last,uint64_t now) const {
        return last && now>last && now-last>6000000000ull && !paused.load();
    }
    template<class Read>
    void change(bool pause,Read now) {
        if (paused.load()==pause) return;
        ++seq;
        const uint64_t stamp=now();
        if (pause) frozen_at=stamp;
        else removed+=stamp-frozen_at.load();
        paused=pause;
        ++seq;
    }
    template<class Read>
    uint64_t tick(Read now) const {
        for (;;) {
            const auto v=seq.load();
            if (v&1) continue;
            const uint64_t raw=paused.load()?frozen_at.load():now();
            const auto skip=removed.load();
            if (seq.load()==v) return raw-skip;
        }
    }
    void wait_media() const {
        while (paused.load()) std::this_thread::sleep_for(std::chrono::milliseconds(8));
    }
};
inline HomeClock home;
// 系统覆盖层和后台执行是不同字段。状态读取失败时不能把程序困在暂停中。
struct alignas(16) ShellStatus {
    int32_t count{};
    uint8_t overlay{},background{},reserved[506]{};
    bool away(int rc) const { return rc==0 && background==1 && overlay<=1; }
};
static_assert(sizeof(ShellStatus)==512);
}
