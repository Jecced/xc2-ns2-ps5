"""从指定的 Savage Wind 源树构建 XC2 专用的 FSR 3.1 Vulkan 变体。"""
from pathlib import Path
import subprocess
import sys

from temporal_shader import patch

sw, out = map(Path, sys.argv[1:])
out.mkdir(parents=True, exist_ok=True)
sdk = sw / "third_party/FidelityFX/sdk"
vk = sw / "runtime/nvn/vulkan"
generator = (sw / "tools/ffx_shaders.py").read_text(encoding="utf-8")
for feature in ("HDR_COLOR_INPUT", "INVERTED_DEPTH"):
    flag = "FFX_FSR3UPSCALER_OPTION_" + feature + "="
    generator = patch(generator, flag + "0", flag + "1")
generator = patch(generator, "        with open(o, 'rb') as f:", """
        subprocess.run(['spirv-val', '--target-env', 'vulkan1.2', o], check=True)
        with open(o, 'rb') as f:""")
script = out / "gen.py"
script.write_text(generator, encoding="utf-8")
header = out / "ffx_fsr3upscaler_vk.h"
subprocess.run([sys.executable, str(script), str(sdk), str(header),
                "glslangValidator", "--effects", "fu"], check=True)

source = (vk / "fsr3.cpp").read_text(encoding="utf-8")
source = patch(source, '#include "../../rt.h"', """
extern "C" void xc_fsr_log(const char*, ...);
#define LOG xc_fsr_log""")
source = patch(source, "    vk_gpuprof_mark(cb, buf);", "    (void)cb;")
source = patch(source, '    cd.flags = getenv("SAVAGEWIND_FSR3_DEBUG") ? FFX_FSR3UPSCALER_ENABLE_DEBUG_CHECKING : 0;', """
    cd.flags = FFX_FSR3UPSCALER_ENABLE_DEPTH_INVERTED |
               FFX_FSR3UPSCALER_ENABLE_HIGH_DYNAMIC_RANGE |
               FFX_FSR3UPSCALER_ENABLE_AUTO_EXPOSURE;""")
source = patch(source, '    dd.reactive = resource(&d->reactive, false, L"FSR3_Reactive");', "")
source = patch(source, 'getenv("SAVAGEWIND_FSR3_VIEW") != NULL', "false")
entry = 'extern "C" bool fsr3_dispatch(const Fsr3Dispatch *d) {'
source = patch(source, entry, """
// 在场景资源占满显存前建好上下文。仅准备固定尺寸资源，不提交命令或写入历史。
extern "C" void xc_fsr_reserve(VkDevice dev, VkPhysicalDevice phys, VkExtent2D size) {
    if (have_ctx) return;
    Fsr3Dispatch d{};
    d.dev = dev;
    d.phys = phys;
    d.output.width = d.color.width = size.width;
    d.output.height = d.color.height = size.height;
    try {
        if (make_context(&d)) LOG("[fsr3] reserve ready");
    } catch (...) {
        LOG("[fsr3] reserve failed");
    }
}
""" + entry)
(out / "fsr3.cpp").write_text(source, encoding="utf-8")
