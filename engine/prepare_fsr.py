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

# 该版本的 Vulkan 后端在两个上下文之间共用一条 GPU 作业队列。
# 计算大小与布局都只分配一次，保持 SDK 原有的 256 个作业上限。
backend = (sdk / "src/backends/vk/ffx_vk.cpp").read_text(encoding="utf-8")
if backend.count("pGpuJobs[") != 2 or backend.count("FFX_MAX_GPU_JOBS") != 3:
    raise ValueError("需重新核对 GPU 作业队列布局")
for prefix in ("maxContexts", "backendContext->maxEffectContexts"):
    size = "FFX_MAX_GPU_JOBS * sizeof(FfxGpuJobDescription)"
    backend = patch(backend, prefix + " * " + size, size)
backend = patch(backend, "    FFX_ASSERT(backendContext->gpuJobCount < FFX_MAX_GPU_JOBS);", """
    if (backendContext->gpuJobCount >= FFX_MAX_GPU_JOBS)
        return FFX_ERROR_INSUFFICIENT_MEMORY;""")
# 512 是资源表容量，原版按每组每种描述符各 512 个估算，且重复统计采样器。
# 保持集合、上下文、每帧重用次数和在途帧数不变，分别按管线绑定上限计。
begin = backend.index("        VkDescriptorPoolSize poolSizes[] = {")
end = backend.index("        descriptorPoolCreateInfo.sType", begin)
if backend[begin:end].count("FFX_MAX_RESOURCE_COUNT") != 6:
    raise ValueError("需重新核对 FSR 描述符池")
backend = patch(backend, backend[begin:end], """
        const uint32_t sets = backendContext->maxEffectContexts * FFX_MAX_PASS_COUNT *
                              MAX_PIPELINE_USAGE_PER_FRAME * FFX_MAX_QUEUED_FRAMES;
        VkDescriptorPoolSize poolSizes[] = {
            {VK_DESCRIPTOR_TYPE_SAMPLER, sets * FFX_MAX_SAMPLERS},
            {VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, sets * FFX_MAX_NUM_SRVS},
            {VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, sets * FFX_MAX_NUM_UAVS},
            {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, sets * FFX_MAX_NUM_CONST_BUFFERS},
            {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, sets * (FFX_MAX_NUM_SRVS + FFX_MAX_NUM_UAVS)},
        };
""")
backend = patch(backend, "descriptorPoolCreateInfo.poolSizeCount = 6;",
                "descriptorPoolCreateInfo.poolSizeCount = sizeof(poolSizes)/sizeof(*poolSizes);")
backend = patch(backend,
    "descriptorPoolCreateInfo.maxSets = backendContext->maxEffectContexts * FFX_MAX_PASS_COUNT * MAX_PIPELINE_USAGE_PER_FRAME * FFX_MAX_QUEUED_FRAMES;",
    "descriptorPoolCreateInfo.maxSets = sets;")
backend = 'extern "C" void xc_fsr_log(const char*, ...);\n' + backend
# 创建上下文的静态纹理阶段尚未提交 GPU 工作。若中途耗尽显存，释放已登记的
# 图像、缓冲及后端。后续创建管线或分发阶段的失败不能走这条路径。
backend = patch(backend, 'FfxErrorCode allocateDeviceMemory(BackendContext_VK* backendContext,',
    '''static thread_local bool xc_image_oom=false;
extern "C" void xc_begin_fsr_create() { xc_image_oom=false; }
extern "C" void xc_rollback_fsr_images(FfxInterface* api) {
    if (!xc_image_oom || !api || !api->scratchBuffer) return;
    auto* b=static_cast<BackendContext_VK*>(api->scratchBuffer);
    if (b->refCount!=1 || !b->pEffectContexts || !b->pResources) return;
    auto& e=b->pEffectContexts[0];
    if (!e.active || e.nextStaticResource>FFX_MAX_RESOURCE_COUNT) return;
    for (uint32_t i=1;i<e.nextStaticResource;++i) {
        FfxResourceInternal res{static_cast<int32_t>(i)};
        api->fpDestroyResource(api,res,0);
    }
    api->fpDestroyBackendContext(api,0);
    xc_fsr_log("rolled back FSR image allocations");
}
FfxErrorCode allocateDeviceMemory(BackendContext_VK* backendContext,''')
backend = patch(backend, '    VkResult result = backendContext->vkFunctionTable.vkAllocateMemory(backendContext->device, &allocInfo, nullptr, &backendResource->deviceMemory);',
    '''    VkResult result = backendContext->vkFunctionTable.vkAllocateMemory(backendContext->device, &allocInfo, nullptr, &backendResource->deviceMemory);
    if (result!=VK_SUCCESS) {
        backendResource->deviceMemory=VK_NULL_HANDLE;
        if (result==VK_ERROR_OUT_OF_DEVICE_MEMORY || result==VK_ERROR_OUT_OF_HOST_MEMORY)
            xc_image_oom=true;
    }''')
for error in ("FFX_ERROR_BACKEND_API_ERROR", "FFX_ERROR_OUT_OF_MEMORY"):
    backend = backend.replace("return " + error + ";",
        'do { xc_fsr_log("backend failure %s line=%d",__func__,__LINE__); return ' + error + '; } while (0);')
(out / "ffx_vk.cpp").write_text(backend, encoding="utf-8")
source = (vk / "fsr3.cpp").read_text(encoding="utf-8")
source = patch(source, '#include "../../rt.h"', """
extern "C" void xc_fsr_log(const char*, ...);
#define LOG xc_fsr_log""")
source = patch(source, "    vk_gpuprof_mark(cb, buf);", "    (void)cb;")
source = patch(source, 'static bool make_context(const Fsr3Dispatch *d) {', '''
extern "C" void xc_begin_fsr_create();
extern "C" void xc_rollback_fsr_images(FfxInterface*);
static bool make_context(const Fsr3Dispatch *d) {''')
source = patch(source, '    e = ffxFsr3UpscalerContextCreate(&ctx, &cd);', '''
    xc_begin_fsr_create();
    e = ffxFsr3UpscalerContextCreate(&ctx, &cd);
    if (e!=FFX_OK) xc_rollback_fsr_images(&cd.backendInterface);''')
source = patch(source, '    cd.flags = getenv("SAVAGEWIND_FSR3_DEBUG") ? FFX_FSR3UPSCALER_ENABLE_DEBUG_CHECKING : 0;', """
    cd.flags = FFX_FSR3UPSCALER_ENABLE_DEPTH_INVERTED |
               FFX_FSR3UPSCALER_ENABLE_HIGH_DYNAMIC_RANGE |
               FFX_FSR3UPSCALER_ENABLE_AUTO_EXPOSURE;""")
source = patch(source, '    dd.reactive = resource(&d->reactive, false, L"FSR3_Reactive");', "")
source = patch(source, 'getenv("SAVAGEWIND_FSR3_VIEW") != NULL', "false")
entry = 'extern "C" bool fsr3_dispatch(const Fsr3Dispatch *d) {'
source = patch(source, "    scratch = scratch_alloc(n);", """
    LOG("[fsr3] scratch bytes=%zu", n);
    scratch = scratch_alloc(n);""")
source = patch(source, "    static bool failed;\n    if (failed) return false;", """
    if (failed || creation_failed) return false;""")
source = patch(source, "        failed = true;  // (no FSR 3 this run: the scene goes on with the game's own composite)",
               "        creation_failed = true;")
source = patch(source, entry, """
static bool failed, creation_failed;
extern "C" bool xc_fsr_active() { return have_ctx; }
// 仅显式切换后重试创建。运行时异常仍保持停用。
extern "C" void xc_fsr_retry() { creation_failed = false; }
""" + entry)
(out / "fsr3.cpp").write_text(source, encoding="utf-8")
