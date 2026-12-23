// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstring>

namespace xc::builtin {
inline constexpr uint64_t money_site=0x33c5dc, exp_site=0x33d038, hp_site=0x5fe180;
inline constexpr uint32_t cap=999999999;
inline constexpr unsigned factors[]={1,2,4,8,16};

struct Settings {
    std::atomic<bool> ready{},protect{};
    std::atomic<unsigned> exp{1},money{1};
    std::atomic<unsigned> protected_hits{},exp_hits{},money_hits{};
    void reset() {
        protect=false;
        exp=1;
        money=1;
    }
};
inline Settings session;

// 只改加法右侧的正增量。负数、异常输入及原本已到达上限的结算沿用游戏逻辑。
constexpr uint32_t increase(uint32_t current,uint32_t delta,unsigned multiplier) {
    if (!delta || delta>cap || current>=cap || delta>=cap-current) return delta;
    if (multiplier!=2 && multiplier!=4 && multiplier!=8 && multiplier!=16) return delta;
    return uint32_t(std::min<uint64_t>(cap-current,uint64_t(delta)*multiplier));
}

// 此处游戏刚刚读取当前 HP，下一条指令用 w21 扣血。只读取状态，不改角色对象。
template<class Mapped>
void apply(Settings& s,uint64_t offset,uint64_t* x,Mapped mapped) {
    if (!s.ready.load(std::memory_order_acquire)) return;
    if (offset==hp_site) {
        if (!s.protect.load() || !uint32_t(x[21]) || !uint32_t(x[9])) return;
        const auto addr=x[8];
        if (addr<0x10000 || addr>UINT64_MAX-24 || (addr&3) || !mapped(addr,24)) return;
        const auto* actor=reinterpret_cast<const unsigned char*>(addr);
        uint32_t max_hp{},hp{};
        std::memcpy(&max_hp,actor+16,4);
        std::memcpy(&hp,actor+20,4);
        if (actor[8]!=1 || hp!=uint32_t(x[9]) || hp>max_hp) return;
        x[21]=0;
        ++s.protected_hits;
        return;
    }
    if (offset!=money_site && offset!=exp_site) return;
    const bool xp=offset==exp_site;
    const auto factor=(xp?s.exp:s.money).load();
    const auto amount=increase(uint32_t(x[0]),uint32_t(x[19]),factor);
    if (amount!=uint32_t(x[19])) {
        x[19]=amount;
        ++(xp?s.exp_hits:s.money_hits);
    }
}
}
