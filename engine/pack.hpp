// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <array>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace xc::pack {
struct Entry {
    uint64_t size, offset, stored;
    unsigned codec;
    uint64_t tag=0; // 目录中内容摘要的前 64 位，辅助区分各资源版本。
};
using Tree = std::map<std::string,Entry>;
struct Index {
    // 来自原包目录的 bf2.arh、bf2.ard 内容摘要，用于识别版本，无需重读整个压缩流。
    std::array<uint8_t,64> archive_id{};
    Tree modules;
    std::map<uint64_t,Tree> images;  // 0 表示 Program 1，其他键为追加内容 ID。
};
bool parse(int fd, Index& result);
bool fetch(int fd, uint64_t offset, void* dst, size_t count);
}
