// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace xc::pack {
struct Entry {
    uint64_t size, offset, stored;
    unsigned codec;
};
using Tree = std::map<std::string,Entry>;
struct Index {
    Tree modules;
    std::map<uint64_t,Tree> images;  // 0 表示 Program 1，其他键为追加内容 ID。
};
bool parse(int fd, Index& result);
bool fetch(int fd, uint64_t offset, void* dst, size_t count);
}
