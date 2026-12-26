// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "pack.hpp"
#include <atomic>
namespace xc::pack {
// 在创建来宾线程前挂载一次。表和描述符保持到进程退出。
bool mount(const std::string& path);
bool active();
const std::string& source();
const std::string& cache_base();
const Index& catalog();
bool read_metadata(std::vector<uint8_t>& out);
std::string addon(uint64_t id);
const Tree* image(const std::string& path);
bool module(const std::string& name,std::vector<uint8_t>& out);
bool warm_archive(bool later=false);
void warm_sound();
inline std::atomic<bool> preparing{};
struct IndexPlan {
    struct Job { const Entry* file; const char* label; bool main; };
    std::vector<Job> jobs;
    uint64_t total=0;
    unsigned reused=0;
    std::atomic<unsigned> current{},stop{};
    std::array<std::atomic<uint64_t>,10> progress{};
    uint64_t scanned() const {
        uint64_t bytes=0;
        for (auto& v:progress) bytes+=v.load(std::memory_order_relaxed);
        return bytes;
    }
    std::atomic<bool> finished{};
    bool ok=false;
    IndexPlan();
    void run() noexcept;
};
const char* start_cache();
bool needs_startup();
bool prepare_startup(std::atomic<unsigned>& done,const std::atomic<unsigned>& stop);
bool prepare_audio(std::atomic<unsigned>& done,const std::atomic<unsigned>& stop);
inline constexpr unsigned startup_count=11, audio_count=3;
bool load_audio_pages();
unsigned audio_page_hits();
std::string finish_cache();
unsigned note_slow();
std::string read_stats();
uint64_t warmed();
bool read_linear(const Entry& e,uint64_t pos,void* out,size_t len);
bool read_section(const Entry& e,Segment range,uint64_t pos,void* out,size_t len,
                  const std::atomic<unsigned>& stop);
bool read(const Tree& tree,const std::string& name,uint64_t offset,void* out,size_t n);
uint64_t history();
}
