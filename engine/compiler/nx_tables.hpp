// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "module_bind.hpp"
#include <span>
namespace xc::compiler::nx {
struct LinkedTables {
    uint32_t abi;
    std::span<const FnEntry> functions;
    std::span<const NxResume> resume;
};
}
