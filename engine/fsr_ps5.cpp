// SPDX-License-Identifier: GPL-3.0-or-later
#include <cstdarg>
#include <cstdio>
#include "extras/temporal.h"
#include "nxrt/gfx.h"
#include "nxrt/log.h"
#include "fsr3.h"
#include "dynamic_resolution.hpp"
#include "upscale_recovery.hpp"

extern "C" bool vk_shader_fp16() { return false; }
extern "C" void xc_fsr_log(const char* fmt, ...) {
    char msg[512];
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(msg, sizeof msg, fmt, args);
    va_end(args);
    NXLOG_I("xc2.fsr", "%s", msg);
}

namespace nxrt::extras {
namespace {
struct Backend final : TemporalBackend {
    gfx::Device* dev{};
    const char* name() const override { return "FSR 3.1.4"; }
    static Fsr3Image image(const TemporalImage& i) {
        return {i.image, i.format, i.width, i.height};
    }
    bool evaluate(VkCommandBuffer cb, const TemporalFrame& f) override {
        if (!dev || !cb || !f.render.width || !f.render.height ||
            f.render.width > f.out.width || f.render.height > f.out.height) return false;
        Fsr3Dispatch d{};
        d.dev = dev->device();
        d.phys = dev->physical();
        d.cb = cb;
        d.color = image(f.color);
        d.depth = image(f.depth);
        d.motion = image(f.motion);
        d.output = image(f.output);
        d.render_width = f.render.width;
        d.render_height = f.render.height;
        d.dynamic_resolution = xc::ps5::auto_inputs(f.color.width,f.color.height,f.out.width,f.out.height) ||
            (f.color.width==f.out.width && f.color.height==f.out.height &&
             xc::ps5::dynamic_inputs(f.render.width,f.render.height,f.out.width,f.out.height,
                xc::ps5::dynamic_resolution.request.load()!=0));
        for (int i = 0; i < 2; ++i) {
            d.jitter[i] = f.jitter_px[i];
            d.motion_scale[i] = f.mv_scale[i];
        }
        d.dt_ms = f.frame_ms;
        d.near_ = f.near_z;
        d.far_ = f.far_z;
        d.fov_y = f.fov_y;
        d.sharpness = f.sharpness;
        d.reset = f.reset;
        return fsr3_dispatch(&d);
    }
};
}
void set_ffx_version_live(const char*) {}
std::string temporal_ffx_active_version() { return "FSR 3.1.4"; }
bool temporal_ffx_available() { return fsr3_available(); }
TemporalBackend* temporal_ffx(void* device) {
    static Backend backend;
    backend.dev = static_cast<gfx::Device*>(device);
    return &backend;
}
}
