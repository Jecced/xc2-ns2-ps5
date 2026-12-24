// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <cstring>
#include <string_view>

namespace xc::ps5 {
// 3.0.1 原包中首段演示的语言表。只识别读取范围与表头，既不记录台词也不修改游戏数据。
enum class EventRead { none, movie, speech, chinese };
inline EventRead event_read(std::string_view path,uint64_t pos,const uint8_t* data,uint64_t len) {
    if (!data || !len) return EventRead::none;
    if (path=="/bf2.ard") {
        constexpr uint64_t start=21968;
        if (pos>start || len<32 || start-pos>len-32) return EventRead::none;
        const auto* p=data+(start-pos);
        const uint8_t prefix[]={1,0,0,0,0x3c,2,0,0,12,0,0,0,'B','D','A','T',2,0};
        if (std::memcmp(p,prefix,sizeof prefix)==0 && p[28]==4 && p[29]==0) return EventRead::chinese;
    } else if (!pos && path.starts_with("/stream/")) {
        if (path.starts_with("/stream/movie/") && path.ends_with(".webm")) return EventRead::movie;
        if (path.starts_with("/stream/sev/") && path.ends_with(".nop")) return EventRead::speech;
    }
    return EventRead::none;
}
}
