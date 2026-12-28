# SPDX-License-Identifier: GPL-3.0-or-later
"""在渲染线程切换超分资源，错误时仍然向游戏输出本帧。"""


def apply(s, once):
    s = '#include "upscale_recovery.hpp"\n' + s
    # 只从送显结束的渲染线程进入。调用方已确认整个队列空闲和所有提交完成。
    s = once(s, "void dlss_replay_shutdown() {", """extern "C" void xc_drop_resize_images() {
    if (xc_fsr_active()) fsr3_destroy();
    std::lock_guard<std::mutex> lk(g_mu);
    for (NetGpu* n:g_nets) {
        if (n->dead) continue;
        destroy_images(*n);
        n->sdk_valid=false;
        n->sdk_in=n->sdk_out={};
        n->recovery.reset();
    }
}

void dlss_replay_shutdown() {""")
    s = once(s, "struct NetGpu {", """struct NetGpu {
    xc::ps5::UpscaleRecovery recovery;""")
    # stash 可能淘汰首项或让 vector 扩容。先取出命中项，不能继续用失效的引用。
    s = once(s, """            stash(n, i);
            i.img = c.img;""", """            auto hit = c.img;
            n.cache.erase(n.cache.begin() + static_cast<long>(k));
            stash(n, i);
            i.img = hit;""")
    s = once(s, """            i.name = name;
            n.cache.erase(n.cache.begin() + static_cast<long>(k));""", "            i.name = name;")
    s = once(s, "float half_to_float(uint16_t h) {",
             '#include "upscale_fallback.inc"\n\nfloat half_to_float(uint16_t h) {')
    s = once(s, "    const VkExtent2D allocation = dynamic ? out : in;", """
    const bool auto_input=xc::ps5::auto_inputs(in.width,in.height,out.width,out.height);
    const VkExtent2D allocation = dynamic ? out : auto_input ? VkExtent2D{1280,720} : in;""")
    s = once(s, "    if (selected) xc_fsr_retry();", """    if (selected) xc_fsr_retry();
    if (selected) n.recovery.reset();""")
    s = once(s, "    if (u == Upscaler::Fsr3 || u == Upscaler::Dlss) {", """
    auto direct=[&] {
        h.valid=n.sdk_valid=false;
        if (!xc_direct_color(f,color,out,c,ro,in_img,out_img)) {
            static unsigned misses=0;
            if (++misses==1 || misses%600==0)
                NXLOG_E("xc2.temporal","direct copy unavailable %s -> %s",fmt_name(color),fmt_name(out));
            return;
        }
        ++n.evals;
        g_in_use.store(static_cast<int>(Upscaler::Bilinear),std::memory_order_relaxed);
        report(0);
    };
    auto release_cache=[&] {
        for (auto& entry:n.cache) {
            gfx::Image old=entry.img;
            if (old) gpu::defer_destroy([old]() mutable { device().destroy_image(old); });
        }
        n.cache.clear();
    };
    if (n.recovery.wait()) { direct(); return; }
    if (!n.recovery.sdk_blocked && (u == Upscaler::Fsr3 || u == Upscaler::Dlss)) {""")
    s = once(s, "            blit_out(f, n.sdk[3].img, out, ro);",
             "            n.recovery.recovered();\n            blit_out(f, n.sdk[3].img, out, ro);")
    s = once(s, "        static bool told = false;\n        if (!told) {\n            told = true;\n            NXLOG_W(kTag, \"%s dispatch unavailable", """
        n.recovery.sdk_blocked=true;
        n.sdk_valid=h.valid=false;
        reset=true;
        release_cache();
        xc::ps5::reset_requested=true;
        static bool told = false;
        if (!told) {
            told = true;
            NXLOG_W(kTag, "%s dispatch unavailable""")
    s = once(s, "    if (mode != 2 && n.sdk[0].img) {", """
    if (n.sdk[0].img || n.sdk[1].img || n.sdk[2].img || n.sdk[3].img) {""")
    s = once(s, "    // the built-in upscaler\n", """
    auto unavailable=[&] {
        for (Img& image:h.img) retire(image);
        release_cache();
        if (!n.recovery.delay) {
            xc::ps5::reset_requested=true;
            NXLOG_W("xc2.temporal","history unavailable, direct scene copy %ux%u -> %ux%u",
                    in_img.width,in_img.height,out_img.width,out_img.height);
        }
        n.recovery.failed();
        direct();
    };
    // the built-in upscaler
""")
    s = once(s, "    if (!t) return;\n    if (!ensure(n, h.img[0]",
             "    if (!t) { unavailable(); return; }\n    if (!ensure(n, h.img[0]")
    s = once(s, """    if (!ensure(n, h.img[0], out_img, VK_FORMAT_R16G16B16A16_SFLOAT, "dlss history") ||
        !ensure(n, h.img[1], out_img, VK_FORMAT_R16G16B16A16_SFLOAT, "dlss history"))
        return;""", """    if (!ensure(n, h.img[0], out_img, VK_FORMAT_R16G16B16A16_SFLOAT, "dlss history") ||
        !ensure(n, h.img[1], out_img, VK_FORMAT_R16G16B16A16_SFLOAT, "dlss history")) {
        unavailable();
        return;
    }""")
    return once(s, """    if (!set) return;
    gpu::memory_barrier(f.cb);
    to_general(f, h.img[0]);""", """    if (!set) { unavailable(); return; }
    if (n.recovery.delay) NXLOG_I("xc2.temporal","history restored");
    n.recovery.recovered();
    gpu::memory_barrier(f.cb);
    to_general(f, h.img[0]);""")
