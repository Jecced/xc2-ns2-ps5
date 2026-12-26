// SPDX-License-Identifier: GPL-3.0-or-later
#include "shader_archive.hpp"
#include "first_use.hpp"
#include <chrono>
#include "nxrt/log.h"
namespace xc::compiler {
std::string prepare_shaders(const std::string& root,std::atomic<unsigned>& progress,const std::atomic<unsigned>& stop) {
    using namespace std::chrono;
    const auto start=steady_clock::now();
    ShaderArchive result;
    bool ok=result.prepare(root,progress,stop);
    xc::ps5::new_shader_bundle.store(ok && !stop && !result.reused && result.compiled!=0,
                                     std::memory_order_release);
    NXLOG_I("program","shaders ready=%d reuse=%d compiled=%u time_ms=%.0f",
        int(ok),int(result.reused),result.compiled,duration<double,std::milli>(steady_clock::now()-start).count());
    nxrt::log_flush();
    return ok && !stop ? result.selected : std::string{};
}
}
