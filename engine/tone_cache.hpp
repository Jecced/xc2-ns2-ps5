// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <array>
#include <cstdint>
#include <string>

namespace xc::ps5 {
// 仅由 NVN 回放线程访问。上游两次分类都以完整的着色器哈希为键。
struct ToneMatch {
    bool generic{},xc2{};
};
class ToneCache {
    struct Slot {
        std::string key;
        uint64_t generation{};
        ToneMatch match{};
    };
    std::array<Slot,1024> slots{};
public:
    template<class Detect>
    ToneMatch lookup(uint64_t index,const std::string& hash,uint64_t gen,Detect detect) {
        if (hash.empty()) return detect();
        auto& slot=slots[index % slots.size()];
        if (slot.generation!=gen || slot.key!=hash) {
            auto result=detect();
            slot.key=hash;
            slot.generation=gen;
            slot.match=result;
        }
        return slot.match;
    }
};
}
