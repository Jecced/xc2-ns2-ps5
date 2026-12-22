// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace xc {
struct Band { float amplitude, hz; };
class Haptics {
    float phase[2]{}, envelope[2]{};
public:
    // 48 kHz，双声道交错。空闲时仍可传入零强度以平滑结束波形。
    bool render(Band low, Band high, int percent, std::span<int16_t> pcm);
};

struct Summary { uint32_t samples{}, median_us{}, p99_us{}, worst_us{}, over_budget{}, p95_us{}; double low_fps{}; };
class FrameTimes {
    std::array<uint32_t,240> window{};
    unsigned index{}, used{};
public:
    void push(uint64_t ns);
    Summary summarize(uint32_t budget_us=16667) const;
};

// 由上层提供稳定的 ABI、输入和编译选项身份。不能复用仅由程序版本号标识的缓存。
inline constexpr size_t cache_header_size=48;
struct CacheId { uint64_t abi, inputs, options; };
enum class WriteResult { failed, replaced, durable };
WriteResult replace_file(const char* path, std::span<const uint8_t> bytes);
WriteResult save_cache(const char* path, CacheId id, std::span<const uint8_t> bytes);
// 调用方提供预期长度。失败时忽略缓冲区内容。
bool load_cache(const char* path, CacheId id, std::span<uint8_t> dst);
}
