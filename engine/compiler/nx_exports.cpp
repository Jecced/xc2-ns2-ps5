// SPDX-License-Identifier: GPL-3.0-or-later
#include "nx_exports.hpp"
#include <nxrecomp/ctx.h>
#include <cxxabi.h>
#include <cstring>

extern "C" {
uint64_t xc_pacibsp(uint64_t,uint64_t);
uint64_t xc_autibsp(uint64_t,uint64_t);
void xc_retab(uint64_t,uint64_t);
uint64_t xc_pacia(uint64_t,uint64_t);
uint64_t xc_autia(uint64_t,uint64_t);
uint64_t xc_pacga(uint64_t,uint64_t);
bool xc_local_event(bool);
void xc_stg(uint64_t);
int xc_scene_probe(uint64_t,uint64_t,uint32_t*);
uint64_t xc_metadata_pc(uint64_t);
uint32_t xc_voice_edge(uint32_t,uint64_t,uint32_t);
void xc_voice_cursor(float,float);
uint32_t xc_native_caption(uint32_t,uint64_t);
}
namespace xc::compiler::nx {
std::span<const GameExport> engine_exports() {
    using __cxxabiv1::__cxa_guard_acquire;
    using __cxxabiv1::__cxa_guard_release;
    using std::memcpy;
    using std::memset;
#define XC_API(name) {#name,reinterpret_cast<void*>(&name)}
    static const GameExport api[]={
        XC_API(__cxa_guard_acquire),
        XC_API(__cxa_guard_release),
        XC_API(call_indirect),
        XC_API(guest_mrs),
        XC_API(guest_svc),
        XC_API(guest_trap),
        XC_API(host_import),
        XC_API(memcpy),
        XC_API(memset),
        XC_API(nx_catch_call),
        XC_API(nx_hook_entry),
        XC_API(nx_site_inline),
        XC_API(nx_site_midhook),
        XC_API(nx_spin_hook),
        XC_API(stx_diag),
        XC_API(xc_autia),
        XC_API(xc_autibsp),
        XC_API(xc_local_event),
        XC_API(xc_metadata_pc),
        XC_API(xc_native_caption),
        XC_API(xc_pacga),
        XC_API(xc_pacia),
        XC_API(xc_pacibsp),
        XC_API(xc_retab),
        XC_API(xc_scene_probe),
        XC_API(xc_stg),
        XC_API(xc_voice_cursor),
        XC_API(xc_voice_edge),
    };
#undef XC_API
    return api;
}
}
