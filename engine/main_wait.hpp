// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <atomic>
#include <cstdint>
namespace xc::ps5 {
inline std::atomic<uint64_t> field_main_id{};
// 只给主线程的无期限条件变量等待预留短暂轮询。显式的全局策略优先。
inline int64_t wait_ticks(int64_t global,int64_t local,bool main,int kind,int64_t timeout) {
    return !global && main && kind==2 && timeout<0 ? local : global;
}
}
