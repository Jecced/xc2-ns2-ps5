// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <atomic>
#include <cstdint>
#include <new>
#include "memory_relief.hpp"

namespace xc::ps5 {
inline std::atomic<unsigned> av1_sessions{};
inline bool decoding_av1() { return av1_sessions.load(std::memory_order_relaxed)!=0; }
inline std::atomic<uint64_t> prep_resume_ns{};
inline bool prep_blocked(uint64_t now) {
    return relief.conserve() || now<prep_resume_ns.load(std::memory_order_relaxed);
}
inline void backoff(uint64_t now) {
    prep_resume_ns.store(now+500000000ull,std::memory_order_relaxed);
}
template<class T> void rearm_texture(T* t,uint32_t gen) {
    uint32_t expected=gen|0x80000000u;
    t->prep_sched.compare_exchange_strong(expected,0u,std::memory_order_relaxed);
    if (t->prep_prov.load(std::memory_order_relaxed)==(gen|0x80000000u)) t->cpu_dirty.store(true);
}
template<class Job> bool with_memory(Job job) {
    try { job(); return true; }
    catch (const std::bad_alloc&) { return false; }
}
}
