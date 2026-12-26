// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <span>
#include <string>
#include <vector>
namespace xc::compiler {
struct Lowered {
    unsigned stage=0;
    uint32_t texture=~0u;
    uint32_t table_begin=0,table_end=0,shared_bytes=0;
    std::vector<uint64_t> instructions;
    std::vector<uint32_t> offsets,branches;
    std::string error;
    uint32_t at=0;
};
Lowered translate(std::span<const uint8_t> code,std::span<const uint8_t> control);
}
