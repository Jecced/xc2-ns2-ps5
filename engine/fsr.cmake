set(SW "$ENV{SW_SOURCE}")
set(VK_SW "${SW}/runtime/nvn/vulkan")
set(FX "${SW}/third_party/FidelityFX/sdk")
set(GEN "${XC_ENGINE_SOURCE}/ffx")
file(GLOB shared CONFIGURE_DEPENDS "${FX}/src/shared/*.cpp")
add_library(xc_fsr OBJECT "${GEN}/fsr3.cpp" "${VK_SW}/ffx_shaders.cpp"
  "${FX}/src/components/fsr3upscaler/ffx_fsr3upscaler.cpp"
  "${FX}/src/backends/vk/ffx_vk.cpp" ${shared})
target_compile_definitions(xc_fsr PRIVATE SW_FSR3=1 VK_NO_PROTOTYPES)
target_include_directories(xc_fsr PRIVATE "${FX}/include" "${FX}/src/components" "${FX}/src/shared"
  "${FX}/src/backends/shared" "${FX}/include/FidelityFX/gpu" "${GEN}" "${VK_SW}"
  "${T}/volk" "${T}/vulkan-headers/include")
target_compile_options(xc_fsr PRIVATE -O2 -w "SHELL:-include volk.h"
  "SHELL:-include '${FX}/../ffx_compat.h'" "-ffile-prefix-map=${SW}=savagewind")
set_source_files_properties(fsr_ps5.cpp PROPERTIES INCLUDE_DIRECTORIES "${VK_SW}")
