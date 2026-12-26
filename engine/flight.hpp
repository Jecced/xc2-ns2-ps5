// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>

namespace xc::ps5 {
struct Flight {
    std::atomic<const char*> stage{"boot"};
    std::atomic<uint64_t> frame{},timeouts{};
    std::atomic<int> error{};
    std::atomic<uint64_t> last_setup_frame{UINT64_MAX};
    // 加载页结束后游戏还要挂载资源、初始化引擎。只给最后一次成功送显
    // 留出一次启动间隔。下一帧进入围栏等待或驱动报错后仍按正常阈值检查。
    bool waiting_for_game(uint64_t last_ns,uint64_t now_ns) const {
        const auto mark=last_setup_frame.load();
        return mark!=UINT64_MAX && mark==frame.load() &&
            now_ns>=last_ns && now_ns-last_ns<=30000000000ull &&
            std::string_view(stage.load())=="submitted" && !timeouts.load() && !error.load();
    }
    // 仅在成功提交加载页后，第一帧开始时刷新一次监控时钟。
    // 先发布心跳再撤销加载标记，避免监控线程在两次写入之间读取旧心跳。
    template<class Heartbeat>
    void begin(uint64_t next,Heartbeat beat) {
        const auto mark=last_setup_frame.load();
        if(mark!=UINT64_MAX) {
            if(mark==frame.load() && next==mark+1 &&
               std::string_view(stage.load())=="submitted" && !timeouts.load() && !error.load())
                beat();
            last_setup_frame=UINT64_MAX;
        }
        frame=next;
    }
    std::string report() const {
        char line[256];
        std::snprintf(line,sizeof line,"last_frame=%llu stage=%s timeouts=%llu result=%d\n",
            static_cast<unsigned long long>(frame.load()),stage.load(),
            static_cast<unsigned long long>(timeouts.load()),error.load());
        return line;
    }
};
inline Flight flight;
}
