// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <atomic>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <string_view>

namespace xc::story {
struct Line {
    char text[512]{};
    uint64_t start{};
    unsigned serial{};
};

// 仅处理可完整复制的普通中文行。特殊控制串、缺失映射或非 UTF-8 交还原控件。
template<class Read>
bool copy_text(Line& line,Read read) {
    char buf[512]{};
    size_t n=0;
    while (n<sizeof buf) {
        if (!read(n,buf[n])) return false;
        if (!buf[n]) break;
        ++n;
    }
    if (!n || n==sizeof buf) return false;
    size_t used=0;
    bool han=false;
    unsigned rows=1;
    for (size_t i=0;i<n;) {
        const size_t start=i;
        unsigned c=static_cast<unsigned char>(buf[i++]);
        if (c=='\r' && i<n && buf[i]=='\n') continue;
        if (c=='\n') { if (++rows>3) return false; }
        else if (c<32 || c==127 || c=='[' || c==']') return false;
        if (c>=128) {
            if (c<194 || c>=240) return false;
            const unsigned count=c<224?1:2;
            if (i+count>n) return false;
            c &= count==1?31:15;
            for (unsigned j=0;j<count;++j) {
                unsigned x=static_cast<unsigned char>(buf[i++]);
                if ((x&192)!=128) return false;
                c=(c<<6)|(x&63);
            }
            if ((count==2 && c<2048) || (c>=0xd800 && c<=0xdfff)) return false;
            if (c>=0x4e00 && c<=0x9fff) han=true;
        }
        // 菜单字体只包含部分标点。
        std::string_view s(buf+start,i-start);
        switch(c) {
        case 0xff01: s="!"; break;
        case 0xff1a: s=":"; break;
        case 0x2026: s="..."; break;
        case 0x2014: s="--"; break;
        case 0x300a: case 0x300b: case 0x300c: case 0x300d:
        case 0x300e: case 0x300f: case 0x201c: case 0x201d: s="\""; break;
        }
        if (s.size()>=sizeof line.text-used) return false;
        std::memcpy(line.text+used,s.data(),s.size());
        used+=s.size();
    }
    line.text[used]=0;
    return han;
}

class Captions {
    std::mutex lock;
    Line current{};
    bool seen_event{};
    unsigned counter{};
public:
    std::atomic<bool> ready{},live{};
    void command(unsigned id) {
        if (id!=0x101 && id!=0x45 && id!=2) return;
        std::lock_guard guard(lock);
        live=false;
    }
    template<class Read>
    bool accept(bool enabled,uint64_t now,Read read) {
        Line next{};
        bool ok=enabled && ready.load() && copy_text(next,read);
        std::lock_guard guard(lock);
        if (ok) {
            next.start=now;
            next.serial=++counter;
            current=next;
            seen_event=false;
        }
        live=ok;
        return ok;
    }
    bool snapshot(uint64_t now,bool event,Line& out) {
        std::lock_guard guard(lock);
        if (!live) return false;
        // 正常由 0x101 清屏。跳过演出或异常退出时防止残留。
        if ((!event && seen_event) || (now>current.start && now-current.start>30000000000ull)) {
            live=false;
            return false;
        }
        seen_event|=event;
        out=current;
        return true;
    }
};
}
