// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "metrics.hpp"
#include <cstring>
#include <memory>
#include <new>
#include <sys/stat.h>

namespace xc::ps5 {
// 当前目标和测试环境均为小端。字段与 Vulkan 的版本一缓存头按字节对齐。
struct PipelineHeader {
    uint32_t size=32,version=1,vendor{},device{};
    std::array<uint8_t,16> uuid{};
};
static_assert(sizeof(PipelineHeader)==32);
inline constexpr size_t cache_limit=512u<<20;
inline std::atomic<bool> snapshot_ready{};
// 预热旧管线也会标脏。已有有效快照时，小批变化留到暂停或下一次合批。
struct SnapshotSchedule {
    uint64_t recorded{};
    unsigned skipped{};
    bool due(bool ready,bool paused,uint64_t total) {
        if (ready && !paused && total>=recorded && total-recorded<32 && skipped<4) {
            ++skipped;
            return false;
        }
        recorded=total;
        skipped=0;
        return true;
    }
};
struct PipelineKey {
    PipelineHeader header{};
    uint32_t driver{};
    uint64_t schema=0x5843325000000001ull;
    CacheId id() const {
        return {schema,uint64_t(header.vendor)<<32|header.device,driver};
    }
    bool matches(std::span<const uint8_t> data) const {
        return data.size()>=sizeof header && data.size()<=cache_limit &&
            std::memcmp(&header,data.data(),sizeof header)==0;
    }
    WriteResult persist(const char* path,std::span<const uint8_t> data) const {
        if (!matches(data)) return WriteResult::failed;
        return save_cache(path,id(),data);
    }
    std::span<uint8_t> restore(const char* path,std::unique_ptr<uint8_t[]>& bytes) const {
        struct stat st{};
        bytes.reset();
        if (!path || !*path) { cache_status="关闭"; return {}; }
        if (::stat(path,&st)!=0) { cache_status="冷启动"; return {}; }
        cache_status="重建";
        if (!S_ISREG(st.st_mode) || st.st_size<0 || uint64_t(st.st_size)<cache_header_size+sizeof header ||
            uint64_t(st.st_size)>cache_limit+cache_header_size) return {};
        size_t n=size_t(st.st_size)-cache_header_size;
        std::unique_ptr<uint8_t[]> buf(new(std::nothrow) uint8_t[n]);
        if (!buf) { cache_status="内存不足"; return {}; }
        std::span<uint8_t> dst(buf.get(),n);
        if (!load_cache(path,id(),dst) || !matches(dst)) return {};
        bytes=std::move(buf);
        cache_status="校验通过";
        return dst;
    }
    // 仅允许调用方明确指定的前一版。设备、驱动以及文件校验仍由 restore 负责。
    std::span<uint8_t> restore_parts(const char* path,std::unique_ptr<uint8_t[]>& bytes,
                                     uint64_t previous,bool& supplement) const {
        supplement=false;
        auto data=restore(path,bytes);
        if(!data.empty() || !previous || !schema) return data;
        auto legacy=*this;
        legacy.schema=previous;
        data=legacy.restore(path,bytes);
        supplement=!data.empty();
        return data;
    }
};
}
