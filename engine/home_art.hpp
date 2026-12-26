// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <atomic>
#include <array>
#include <cstdint>
#include <string>
#include <vector>
namespace xc::art {
using Id=std::array<uint8_t,64>;
enum class Result { unmanaged,unavailable,invalid,custom,declined,registered };
using Register=int(*)();
inline Register register_title=nullptr;
// 只记录本次加载页拥有的描述符。清除回调时精确回收，不碰游戏自己的 HUD 图集。
inline std::atomic<uint64_t> loading_texture{};
Result install(const std::string& sys,const std::string& src,const Id& id,Register reg);
inline constexpr unsigned width=3840,height=2160;
inline constexpr size_t dds_header_size=148,dds_size=dds_header_size+width*height;
// 可选地带回已校验的封面。不要为了读条再次打开文件或解压原包。
bool ready(const std::string& dir,const Id& id,std::vector<uint8_t>* cover=nullptr);
bool build(const std::string& dir,const Id& id,std::atomic<unsigned>& progress,
           const std::atomic<unsigned>& stop,std::vector<uint8_t>* cover=nullptr);
}
