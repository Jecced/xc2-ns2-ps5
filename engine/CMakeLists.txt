# 只编译已有的公开运行时源文件，不扫描任何游戏输入目录。
set(U "${XC_ENGINE_SOURCE}/xc2")
set(B "${XC_ENGINE_SOURCE}/ps5base")
set(E "${U}/third_party/fefw-recomp/runtime")
set(T "${B}/third_party")
set(P "${B}/ps5")
file(GLOB_RECURSE nx CONFIGURE_DEPENDS "${E}/src/*.cpp")
list(FILTER nx EXCLUDE REGEX "/(testtools|os/posix)/|/(memory|overlay|amiibo|movie_mf|video_nvdec|audio_xaudio2|audio_devices|audio_sdl|mods_dll|album|platform|gpu_capture|win_display|nis_spatial|temporal_dlss|temporal_xess|framegen_ffx|framegen|nvn_gpu_stub|play_selftest|play_vpad|cpu_info|crash|stackwalk|symbols|haptic|pad_diag|starvation_guard|unmapped|amiibo_posix|audio_devices_sdl)\\.cpp$")
file(STRINGS "${U}/xc2/release/CMakeLists.txt" entries REGEX "xc2/src/.+[.]cpp\"$")
set(modules "")
foreach(row IN LISTS entries)
  string(REGEX MATCH "xc2/src/[^\"]+[.]cpp" src "${row}")
  list(APPEND modules "${U}/${src}")
endforeach()
list(LENGTH modules n)
if(NOT n EQUAL 32)
  message(FATAL_ERROR "XC2 组件清单变化 ${n}")
endif()
file(GLOB zstd "${T}/zstd/lib/common/*.c" "${T}/zstd/lib/compress/*.c" "${T}/zstd/lib/decompress/*.c")
# 大型单帧解码是启动关键路径，仅覆盖读包和 Zstd 的体积优化选项。
set_property(SOURCE seek.cpp ${zstd} APPEND PROPERTY COMPILE_OPTIONS -O3)
# 实机每帧约一万条 NVN 指令。仅为录制、回放和资源查找覆盖 -Os，保留原浮点语义。
set(nvn_hot "")
foreach(unit IN ITEMS api_cmdbuf api_cmd_work api_cmd_state api_vertex nvn_cmd_handles
    nvn_loader nvn_register nvn_objects nvn_gpu nvn_gpu_pool nvn_gpu_texture nvn_replay
    nvn_pipeline nvn_texture_registry nvn_texup nvn_present nvn_replay_pbr_hdr
    nvn_replay_workbench api_device nvn_hudless)
  list(APPEND nvn_hot "${E}/src/gfx/nvn/${unit}.cpp")
endforeach()
set_property(SOURCE ${nvn_hot} APPEND PROPERTY COMPILE_OPTIONS -O3 -mtune=znver2)
set_property(SOURCE "${E}/src/gfx/nvn/nvn_pipeline.cpp" APPEND PROPERTY COMPILE_OPTIONS -msse4.2)
set_property(SOURCE "${E}/src/core/dispatch.cpp" APPEND PROPERTY COMPILE_OPTIONS -O3 -mtune=znver2)
option(XC_PS5_HOT_LTO "仅对 NVN、调度和内核热路径使用 Zen 2 和 ThinLTO" OFF)
if(XC_PS5_HOT_LTO)
  foreach(unit IN ITEMS kernel_sync svc svc_thread thread handles time)
    set_property(SOURCE "${E}/src/kernel/${unit}.cpp" APPEND PROPERTY COMPILE_OPTIONS -O3 -march=znver2 -flto=thin)
  endforeach()
  set_property(SOURCE ${nvn_hot} "${E}/src/core/dispatch.cpp" APPEND PROPERTY COMPILE_OPTIONS -march=znver2 -flto=thin)
endif()
# 使用上游模块表接口，私有模块由最终宿主注册。
set_source_files_properties("${U}/xc2/src/xc2_boot.cpp" PROPERTIES COMPILE_DEFINITIONS XC2_RT_DLL=1)
# audren 的断言带有 __FILE__，避免本机构建根目录进入目标文件。
set_source_files_properties("${E}/src/services/audio.cpp" PROPERTIES
  COMPILE_OPTIONS "-ffile-prefix-map=${XC_ENGINE_SOURCE}=external")
# 与引擎共用 Volk 派发表，防止按函数地址调用 Vulkan 的全局指针。
target_compile_options(xc_framegen PRIVATE -include "${T}/volk/volk.h")
target_compile_definitions(xc_framegen PRIVATE VK_NO_PROTOTYPES)
target_include_directories(xc_framegen BEFORE PRIVATE "${T}/vulkan-headers/include" "${T}/volk")
list(FILTER nx EXCLUDE REGEX "/temporal_ffx[.]cpp$")
include(fsr.cmake)
add_library(xc_engine STATIC compat.cpp home_art.cpp shader_sources.cpp pack.cpp seek.cpp package.cpp ${nx} ${modules}
  fsr_ps5.cpp $<TARGET_OBJECTS:xc_fsr>
  "${E}/games/xc2ns2/xc2ns2_core.cpp" "${E}/games/xc2ns2/xc2ns2_data.cpp"
  "${P}/xc3n2_memory_ps5.cpp" "${P}/xc3n2_audio_ps5.cpp" "${P}/xc3n2_platform_ps5.cpp"
  "${P}/xc3n2_stubs_ps5.cpp" "${P}/xc3n2_overlay_ps5.cpp"
  "${T}/tiling/src/tegra_tiling.cpp" "${T}/volk/volk.c" ${zstd}
  "${T}/imgui/imgui.cpp" "${T}/imgui/imgui_draw.cpp" "${T}/imgui/imgui_widgets.cpp"
  "${T}/imgui/imgui_tables.cpp" "${T}/imgui/backends/imgui_impl_vulkan.cpp")
file(STRINGS "${XC_ENGINE_SOURCE}/.xc-mode" xc_mode LIMIT_COUNT 1)
if(xc_mode STREQUAL "1")
  target_compile_definitions(xc_engine PRIVATE XC_DEVTOOLS=1)
elseif(NOT xc_mode STREQUAL "0")
  message(FATAL_ERROR "请重新运行 engine/adapt.py 生成正式或开发版源码")
endif()
target_include_directories(xc_engine PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}" "${XC_ENGINE_SOURCE}/stb"
  "${T}/vulkan-headers/include" "${T}/volk" "${P}" "${P}/include" "${P}/win32_compat"
  "${E}/include" "${E}/src" "${E}/src/gfx" "${E}/src/gfx/play"
  "${E}/src/gfx/nvn/third_party" "${E}/games" "${U}/xc2/src"
  "${U}/third_party/fefw-recomp/recomp/include" "${T}/tiling/include"
  "${U}/third_party/miniz" "${T}/textures/include" "${T}/vma" "${T}/imgui" "${T}/imgui/backends" "${T}/zstd/lib")
target_compile_definitions(xc_engine PRIVATE __PROSPERO__ NOMINMAX WIN32_LEAN_AND_MEAN
  VK_NO_PROTOTYPES IMGUI_IMPL_VULKAN_USE_VOLK ZSTD_DISABLE_ASM NXRT_HAVE_DAV1D=1
  NXRT_HAVE_LIBVPX=0 NXRT_HAVE_VORBIS=1 XC2_MODULES_7=1 XC2_BUILD_STAMP="xc2-ps5-1e1c3e2")
target_compile_options(xc_engine PRIVATE -include "${P}/xc3n2_ps5_compat.h"
  -mfma -mcx16 -Os -Wno-unused-command-line-argument -fdeclspec -ferror-limit=6)
target_link_libraries(xc_engine PUBLIC xc_runtime xc_framegen)
add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/query_sum.inc"
  COMMAND "${GLSLC}" -O -mfmt=c "${CMAKE_CURRENT_SOURCE_DIR}/query_sum.comp"
          -o "${CMAKE_CURRENT_BINARY_DIR}/query_sum.inc"
  DEPENDS query_sum.comp VERBATIM)
target_sources(xc_engine PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/query_sum.inc")
set_source_files_properties("${CMAKE_CURRENT_BINARY_DIR}/query_sum.inc" PROPERTIES HEADER_FILE_ONLY TRUE)
set_property(SOURCE "${E}/src/gfx/nvn/nvn_replay.cpp" APPEND PROPERTY INCLUDE_DIRECTORIES "${CMAKE_CURRENT_BINARY_DIR}")
include(buttons.cmake)
# XC2 增强版的 AV1 软解码。使用上游固定的 dav1d C 源，单独处理 8 位模板。
set(dav "${E}/third_party/dav1d")
file(GLOB davsrc CONFIGURE_DEPENDS "${dav}/src/*.c")
add_library(xc_dav1d STATIC ${davsrc})
set(templates ${davsrc})
list(FILTER templates INCLUDE REGEX "_tmpl[.]c$")
set_source_files_properties(${templates} PROPERTIES COMPILE_DEFINITIONS BITDEPTH=8)
target_include_directories(xc_dav1d PUBLIC "${dav}/include" PRIVATE "${dav}" "${dav}/src" "${dav}/config" "${dav}/include/dav1d")
target_compile_options(xc_dav1d PRIVATE -fno-strict-aliasing -O3)
include(dav1d_simd.cmake)
target_link_libraries(xc_engine PRIVATE xc_dav1d)
include(media.cmake)
# 单独编译发布版的入口，留给用户自己的七份模块在最终链接时解析。
add_library(xc_launcher STATIC "${U}/xc2/src/xc2_stub.cpp")
target_include_directories(xc_launcher PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}"
  "${U}/third_party/fefw-recomp/recomp/include")
target_compile_definitions(xc_launcher PRIVATE XC2_MODULES_7=1 XC2_BUILD_STAMP="xc2-ps5-1e1c3e2")
target_link_libraries(xc_launcher PUBLIC xc_engine)
# 仅托管图片的安装版引入应用登记服务。旧版更新保持原来的系统导入。
if("$ENV{XC_MANAGED_HOME}" STREQUAL "1")
  target_compile_definitions(xc_launcher PRIVATE XC_MANAGED_HOME=1)
endif()
