// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "pack.hpp"
namespace xc::pack {
// 在创建来宾线程前挂载一次。表和描述符保持到进程退出。
bool mount(const std::string& path);
bool active();
const std::string& source();
const Index& catalog();
std::string addon(uint64_t id);
const Tree* image(const std::string& path);
bool module(const std::string& name,std::vector<uint8_t>& out);
bool warm_archive(bool later=false);
const char* start_cache();
bool load_audio_pages();
unsigned audio_page_hits();
std::string finish_cache();
unsigned note_slow();
std::string read_stats();
uint64_t warmed();
bool read(const Tree& tree,const std::string& name,uint64_t offset,void* out,size_t n);
uint64_t history();
}
