// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "pack.hpp"
#include <memory>
#include <atomic>

namespace xc::pack {
class BootCache;
class NupPages;
class Reader {
    struct Impl;
    std::unique_ptr<Impl> p;
public:
    // 输入描述符由调用者管理。临时文件只存放稀疏的历史窗口。
    Reader(int fd,const std::string& scratch,uint64_t budget=4ull<<30,unsigned streams=6,
           uint64_t fastHistory=0);
    ~Reader();
    // 在程序模块就绪后调用一次。任何正式压缩读取都会抢占预热。
    bool warm(const Entry& e,uint64_t limit,bool resume=false);
    // 在游戏线程启动前扫描一个完整条目。只有主归档保留稀疏解码窗口。
    bool scan(const Entry& e,bool main,std::atomic<uint64_t>& progress,
              const std::atomic<unsigned>& stop);
    uint64_t warmed() const;
    uint64_t referenced_history() const;
    bool read(const Entry& e,uint64_t pos,void* out,size_t len);
    bool section(const Entry& e,Segment range,uint64_t pos,void* out,size_t len,
                 const std::atomic<unsigned>& stop) const;
    bool grouped(const Entry& e,uint64_t pos,void* out,size_t len,BootCache* cache=nullptr,
                 NupPages* hot=nullptr);
    uint64_t page_hits() const;
    uint64_t pressure_events() const;
    uint64_t resident_history() const;
    uint64_t spilled_history() const;
    std::string chunk_stats() const;
    uint64_t scratch_bytes() const;
};
}
