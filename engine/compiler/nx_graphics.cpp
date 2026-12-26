// SPDX-License-Identifier: GPL-3.0-or-later
#include "shader_archive.hpp"
#include <chrono>
#include <cstdio>
namespace xc::compiler {
std::string prepare_shaders(const std::string& root,std::atomic<unsigned>& progress,const std::atomic<unsigned>& stop) {
    using namespace std::chrono;
    const auto start=steady_clock::now();
    ShaderArchive result;
    bool ok=result.prepare(root,progress,stop);
    std::fprintf(stderr,"XC2: native shaders ready=%d reuse=%d compiled=%u time_ms=%.0f\n",
        int(ok),int(result.reused),result.compiled,duration<double,std::milli>(steady_clock::now()-start).count());
    return ok && !stop ? result.selected : std::string{};
}
}
