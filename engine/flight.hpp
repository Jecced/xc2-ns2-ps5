// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <string>

namespace xc::ps5 {
struct Flight {
    std::atomic<const char*> stage{"boot"};
    std::atomic<uint64_t> frame{},timeouts{};
    std::atomic<int> error{};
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
