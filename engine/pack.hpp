// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "storage.hpp"
#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace xc::pack {
inline constexpr uint64_t chunk_size=256u<<10;
struct Chunk { uint64_t offset; uint32_t stored,crc; };
using Chunks=std::vector<Chunk>;
class NupIndex;
// 已知可独立解码的块区间，[start,end) 是条目内偏移，base 是首块解码位置。
struct Segment { uint64_t start,end,base; };
struct Entry {
    uint64_t size, offset, stored;
    unsigned codec;
    uint64_t tag=0; // 目录中内容摘要的前 64 位，辅助区分各资源版本。
    std::shared_ptr<const Chunks> chunks{};
    std::shared_ptr<NupIndex> blocks{};
};
using Tree = std::map<std::string,Entry>;
struct Index {
    // 来自原包目录的 bf2.arh、bf2.ard 内容摘要，用于识别版本，无需重读整个压缩流。
    std::array<uint8_t,64> archive_id{};
    // 主程序可选的图标等元数据。缺少这一段不影响游戏内容。
    uint64_t metadata_offset{},metadata_size{};
    Tree modules;
    std::map<uint64_t,Tree> images;  // 0 表示 Program 1，其他键为追加内容 ID。
};
bool parse(int fd, Index& result);
bool fetch(int fd, uint64_t offset, void* dst, size_t count);
bool probe_nup(int fd);
inline bool nup_name(std::string_view name) {
    if (name.size()<=4) return false;
    auto ext=name.substr(name.size()-4);
    return ext[0]=='.' && (ext[1]=='n'||ext[1]=='N') &&
           (ext[2]=='u'||ext[2]=='U') && (ext[3]=='p'||ext[3]=='P');
}
// 每个游戏目录共用原来的缓存前缀，真实文件名只用于打开游戏包。
inline std::string cache_prefix(const std::string& path) {
    if (!nup_name(path)) return path;
    const auto slash=path.rfind('/');
    if(slash==std::string::npos) return "input.nup";
    return storage::cache(path.substr(0,slash))+"/input.nup";
}
}
