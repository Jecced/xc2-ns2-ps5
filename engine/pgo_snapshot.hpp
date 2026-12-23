// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <cstdio>
#include <string>
#include <unistd.h>
#include <profile/InstrProfData.inc>

// 只支持 LLVM 19 的 64 位 IR 边计数。无值采样、覆盖率位图或虚表。
enum {
#define VALUE_PROF_KIND(name, value, desc) name = value,
#include <profile/InstrProfData.inc>
};
using IntPtrT = uintptr_t;
struct Record {
#define INSTR_PROF_DATA(type, llvmtype, name, init) type name;
#include <profile/InstrProfData.inc>
};
struct Header {
#define INSTR_PROF_RAW_HEADER(type, name, init) type name;
#include <profile/InstrProfData.inc>
};
static_assert(INSTR_PROF_RAW_VERSION == 10 && sizeof(Record) == 64 && sizeof(Header) == 128);

extern "C" {
int __llvm_profile_runtime = 0;
extern const uint64_t __llvm_profile_raw_version;
extern const unsigned char __start___llvm_prf_data[], __stop___llvm_prf_data[];
extern const unsigned char __start___llvm_prf_names[], __stop___llvm_prf_names[];
extern const uint64_t __start___llvm_prf_cnts[], __stop___llvm_prf_cnts[];
}

static bool snapshot(const std::string& path) {
    const auto data = __start___llvm_prf_data;
    const auto counters = __start___llvm_prf_cnts;
    const auto names = __start___llvm_prf_names;
    const auto bytes = uintptr_t(__stop___llvm_prf_data) - uintptr_t(data);
    Header h{};
    h.Magic = INSTR_PROF_RAW_MAGIC_64;
    h.Version = __llvm_profile_raw_version;
    h.NumData = bytes / sizeof(Record);
    h.NumCounters = (uintptr_t(__stop___llvm_prf_cnts) - uintptr_t(counters)) / 8;
    h.NamesSize = uintptr_t(__stop___llvm_prf_names) - uintptr_t(names);
    h.CountersDelta = uintptr_t(counters) - uintptr_t(data);
    h.NamesDelta = uintptr_t(names);
    h.ValueKindLast = IPVK_Last;
    if (!h.NumData || bytes % sizeof(Record) || !h.NumCounters || !h.NamesSize) return false;
    const auto tmp = path + ".tmp";
    auto f = std::fopen(tmp.c_str(), "wb");
    if (!f) return false;
    auto write = [f](const void* p, size_t n) { return std::fwrite(p, 1, n, f) == n; };
    bool ok = write(&h, sizeof(h)) && write(data, bytes);
    // 不暂停游戏线程，逐个读取对齐计数器。快照是近似统计，不作为帧率测量。
    uint64_t block[1024];
    for (size_t i = 0; ok && i < h.NumCounters; i += 1024) {
        const auto n = h.NumCounters - i < 1024 ? h.NumCounters - i : 1024;
        for (size_t j = 0; j < n; ++j)
            block[j] = __atomic_load_n(counters + i + j, __ATOMIC_RELAXED);
        ok = write(block, n * sizeof(*block));
    }
    uint64_t pad = 0;
    ok = ok && write(names, h.NamesSize) && write(&pad, (-h.NamesSize) & 7);
    if (std::fclose(f) != 0) ok = false;
    return ok && std::rename(tmp.c_str(), path.c_str()) == 0;
}
