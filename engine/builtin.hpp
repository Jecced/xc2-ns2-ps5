// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstring>

namespace xc::builtin {
inline constexpr uint64_t money_site=0x33c5dc, exp_site=0x33d038, hp_site=0x5fe180;
inline constexpr uint64_t trust_site=0x33ed24, wp_site=0x296788, pickup_site=0x2e0548;
// 增强版 3.0.1 的 getPartySlotHandle(slot, 0) 读取的队伍表指针。
inline constexpr uint64_t party_root_301=0x7100f26a70ULL;
inline constexpr uint32_t cap=999999999;
inline constexpr uint32_t trust_cap=65535, wp_cap=9999999;
inline constexpr unsigned factors[]={1,2,4,8,16};

struct Settings {
    std::atomic<bool> ready{},protect{};
    std::atomic<unsigned> exp{1},money{1};
    std::atomic<unsigned> trust{1},wp{1},pickup{1};
    std::atomic<unsigned> protected_hits{},exp_hits{},money_hits{};
    std::atomic<unsigned> outside_hits{},unknown_hits{};
    std::atomic<unsigned> trust_hits{},wp_hits{},pickup_hits{};
    void reset() {
        protect=false;
        exp=1;
        money=1;
        trust=1;
        wp=1;
        pickup=1;
    }
};
inline Settings session;

// 只改加法右侧的正增量。负数、异常输入及原本已到达上限的结算沿用游戏逻辑。
constexpr bool boosted(unsigned multiplier) {
    return multiplier==2 || multiplier==4 || multiplier==8 || multiplier==16;
}
constexpr uint32_t increase(uint32_t current,uint32_t delta,unsigned multiplier,uint32_t limit=cap) {
    if (!delta || current>=limit || delta>=limit-current || !boosted(multiplier)) return delta;
    return uint32_t(std::min<uint64_t>(limit-current,uint64_t(delta)*multiplier));
}

// 3.0.1 的掉落物数据表编号，仅放行收藏品、宝物、晶片、气瓶和增幅器。
constexpr bool ordinary_drop(uint32_t table) {
    return table==0x97 || table==0x98 || table==0x99 || table==0xa5 || table==0xa6;
}

enum class Recipient { unknown, outside, party };

// 受击组件的所有者持有角色句柄。HP 对象 +8 是引用计数，不能区分敌我。
// 每次结算重读三个御刃者槽位，只比较完整句柄，换人及复用对象时不沿用旧结果。
template<class Mapped>
Recipient recipient(const uint64_t* x,Mapped& mapped,uint64_t party_root) {
    auto read=[&](uint64_t base,uint64_t off,uint64_t& value) {
        if (base<0x10000 || (base&7) || base>UINT64_MAX-off-8 || !mapped(base+off,8)) return false;
        std::memcpy(&value,reinterpret_cast<const void*>(base+off),8);
        return true;
    };
    uint64_t status{},owner{},target{},party{};
    if (!read(x[20],0x10,status) || status!=x[8] || !read(x[20],8,owner) ||
        !read(owner,0xf8,target) || !target || target==UINT64_MAX ||
        !read(party_root,0,party)) return Recipient::unknown;
    bool populated=false;
    for (unsigned slot=0;slot<3;slot++) {
        uint64_t handle{};
        if (!read(party,0x10+slot*0x50,handle)) return Recipient::unknown;
        if (target==handle) return Recipient::party;
        populated|=handle && handle!=UINT64_MAX;
    }
    return populated ? Recipient::outside : Recipient::unknown;
}

// 此处游戏刚刚读取当前 HP，下一条指令用 w21 扣血。只读取状态，不改角色对象。
template<class Mapped>
void apply(Settings& s,uint64_t offset,uint64_t* x,Mapped mapped,uint64_t party_root=party_root_301) {
    if (!s.ready.load(std::memory_order_acquire)) return;
    if (offset==hp_site) {
        if (!s.protect.load() || !uint32_t(x[21]) || !uint32_t(x[9])) return;
        const auto addr=x[8];
        if (addr<0x10000 || addr>UINT64_MAX-24 || (addr&3) || !mapped(addr,24)) {
            ++s.unknown_hits;
            return;
        }
        const auto* actor=reinterpret_cast<const unsigned char*>(addr);
        uint32_t max_hp{},hp{};
        std::memcpy(&max_hp,actor+16,4);
        std::memcpy(&hp,actor+20,4);
        const auto who=hp==uint32_t(x[9]) && hp<=max_hp ?
            recipient(x,mapped,party_root) : Recipient::unknown;
        if (who!=Recipient::party) {
            ++(who==Recipient::outside ? s.outside_hits : s.unknown_hits);
            return;
        }
        x[21]=0;
        ++s.protected_hits;
        return;
    }
    if (offset==pickup_site) {
        // 仅普通拾取分支提交单件时调整参数。背包容量、溢出处理仍由游戏裁定。
        const unsigned factor=s.pickup.load();
        if (!boosted(factor) || uint32_t(x[1])!=1 || !uint32_t(x[0]) || uint32_t(x[0])>INT32_MAX) return;
        const auto record=x[22];
        if (record<0x10000 || record>UINT64_MAX-0x88 || (record&3) || !mapped(record+0x78,16)) return;
        uint32_t fields[4]{};
        std::memcpy(fields,reinterpret_cast<const void*>(record+0x78),sizeof fields);
        if (!ordinary_drop(fields[0]) || fields[1]!=uint32_t(x[0]) || fields[2] || fields[3]) return;
        x[1]=factor;
        ++s.pickup_hits;
        return;
    }
    if (offset==trust_site) {
        // 信赖度在本次加法之后仍走游戏原有的等级判定。
        const auto amount=increase(uint32_t(x[0]),uint32_t(x[20]),s.trust.load(),trust_cap);
        if (amount!=uint32_t(x[20])) {
            x[20]=amount;
            ++s.trust_hits;
        }
        return;
    }
    if (offset==wp_site) {
        // 仅正向奖励分支。可用和累计 WP 共用 w19，保留原本各自的上限。
        const auto factor=s.wp.load();
        const uint32_t delta=x[19];
        if (!boosted(factor) || !delta || delta>=wp_cap || uint32_t(x[8])>wp_cap ||
            uint32_t(x[9])>INT32_MAX) return;
        x[19]=std::min(wp_cap,delta*factor);
        ++s.wp_hits;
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
