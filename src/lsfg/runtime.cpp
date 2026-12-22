// SPDX-License-Identifier: GPL-3.0-or-later
#include "runtime.h"
#include "lsfg_chain.h"
#include <cstdio>
#include <memory>
extern "C" {
#include "../resources.h"
void xc_fg_log(const char*, ...);
}

bool xc_lsfg_supported;


namespace {
using namespace swls;
struct Context {
    Device device;
    VkExtent2D extent;
    Surface target;
    std::unique_ptr<LsfgChain> chain;
    u64 frame{};
    unsigned warm{};
    bool timed[3]{};
    double tick{};
    Context(VkExtent2D e, Surface a, Surface b, Surface out)
        : device(xc_fg_vk.phys, xc_fg_vk.dev, a, b), extent(e), target(out) {}

    void init() {
        char path[512]{};
        if (!xc_resource("lsfg_spirv.cache", nullptr, path, sizeof path)) throw "missing lsfg_spirv.cache";
        std::vector<u32> words(327968 / 4);
        FILE* file = std::fopen(path, "rb");
        if (!file) throw "cannot read lsfg_spirv.cache";
        bool ok = std::fread(words.data(), 1, 327968, file) == 327968 && std::fgetc(file) == EOF && !std::ferror(file);
        std::fclose(file);
        if (!ok) throw "bad cache size";
        LsfgShaders shaders(device, words);
        // 光流长边最多约 1280 像素，最终合成仍在输入分辨率，4K 输出独立。
        const float scale = std::clamp(1280.0f / extent.width, 0.25f, 1.0f);
        chain = std::make_unique<LsfgChain>(device, device, shaders, extent, LSFG_DEFAULT_FORMAT, scale);
        chain->SetTarget(device, 1, 0, 0, target.view);
        VkPhysicalDeviceProperties props{};
        vkGetPhysicalDeviceProperties(xc_fg_vk.phys, &props);
        tick = props.limits.timestampPeriod;
        VkQueryPoolCreateInfo ci{};
        ci.sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO;
        ci.queryType = VK_QUERY_TYPE_TIMESTAMP;
        ci.queryCount = 6;
        if (props.limits.timestampComputeAndGraphics &&
            vkCreateQueryPool(device.dev, &ci, nullptr, &device.queries) != VK_SUCCESS) device.queries = {};
        xc_fg_log("[fg] LSFG Performance: 25 modules, %ux%u, flow %.3f, %zu images, %zu pipelines\n",
                 extent.width, extent.height, scale, device.images.size(), device.pipelines.size());
    }
};
Context* ctx{};
}

void xc_lsfg_release() {
    if (!ctx) return;
    xc_fg_vk.wait_idle();
    delete ctx;
    ctx = nullptr;
}

bool xc_lsfg_ready(u32 w, u32 h, VkImage a, VkImageView av, VkImage b, VkImageView bv, VkImage target, VkImageView view) {
    Surface first{a,av}, second{b,bv}, out{target,view};
    if (ctx && ctx->extent.width == w && ctx->extent.height == h && ctx->target == out &&
        ctx->device.input[0] == first && ctx->device.input[1] == second) return true;
    xc_lsfg_release();
    // 七级光流纹理的末级仍需至少一个像素，极端长宽比也需检查。
    const float scale = std::clamp(1280.0f / w, 0.25f, 1.0f);
    constexpr u32 minimum = 1u << (LSFG_MIP_LEVELS - 1);
    if (w * scale < minimum || h * scale < minimum) return false;
    if (!xc_lsfg_supported) {
        xc_fg_log("[fg] LSFG off: Vulkan features unavailable\n");
        return false;
    }
    try {
        auto next = std::make_unique<Context>(VkExtent2D{w,h}, first, second, out);
        next->init();
        ctx = next.release();
        return true;
    } catch (VkResult e) {
        xc_fg_log("[fg] LSFG off: cache or Vulkan error %d\n", (int)e);
    } catch (const char* reason) {
        xc_fg_log("[fg] LSFG off: %s\n", reason);
    } catch (...) {
        xc_fg_log("[fg] LSFG off: initialization failed\n");
    }
    return false;
}

bool xc_lsfg_warm(unsigned current,bool reset) {
    return ctx && !reset && ctx->warm==2 && (ctx->frame & 1u)==current;
}

bool xc_lsfg_record(VkCommandBuffer cb, u32 slot, unsigned current, bool reset, bool requested) {
    if (!ctx || slot >= 3) return false;
    auto& c = *ctx;
    if (reset || (c.frame & 1u) != current) {
        c.frame = current;
        c.warm = 0;
    }
    // 每帧推进光流历史，只有存在空档才执行匹配、精修和合成。
    bool generate = requested && c.warm == 2;
    auto pool = c.device.queries;
    if (pool && generate) {
        vkCmdResetQueryPool(cb, pool, 2 * slot, 2);
        vkCmdWriteTimestamp(cb, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, pool, 2 * slot);
    }
    c.chain->DispatchShared(cb, c.frame, generate);
    if (generate) {
        c.chain->DispatchGeneration(cb, c.frame, 1, 0, 0, c.target.image, c.extent);
        if (pool) vkCmdWriteTimestamp(cb, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, pool, 2 * slot + 1);
    } else if (c.warm < 2) ++c.warm;
    c.timed[slot] = generate && pool;
    ++c.frame;
    return generate;
}

bool xc_lsfg_gpu_ns(u32 slot, u64* ns) {
    if (!ctx || slot >= 3 || !ctx->timed[slot]) return false;
    ctx->timed[slot] = false;
    u64 ticks[2]{};
    if (vkGetQueryPoolResults(ctx->device.dev, ctx->device.queries, slot * 2, 2, sizeof ticks, ticks, sizeof(u64),
                              VK_QUERY_RESULT_64_BIT) != VK_SUCCESS || ticks[1] < ticks[0]) return false;
    *ns = static_cast<u64>((ticks[1] - ticks[0]) * ctx->tick);
    return true;
}
