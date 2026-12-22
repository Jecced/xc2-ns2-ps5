cmake_minimum_required(VERSION 3.20)
project(xc_runtime LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
option(XC_VULKAN "编译 Vulkan 帧生成模块" ON)
include(CTest)
add_library(xc_pacing INTERFACE)
target_include_directories(xc_pacing INTERFACE include)
if(BUILD_TESTING)
  add_executable(test_pacing tests/pacing.cpp)
  target_link_libraries(test_pacing PRIVATE xc_pacing)
  target_compile_options(test_pacing PRIVATE -UNDEBUG)
  add_test(NAME pacing COMMAND test_pacing)
endif()
if(XC_VULKAN)
  find_path(VK_INCLUDE vulkan/vulkan.h REQUIRED)
  find_path(MIHAWK_ROOT framegen/include/framegen.h REQUIRED)
  set(MH "${MIHAWK_ROOT}/framegen")
  add_library(xc_framegen STATIC
    src/generator.cpp src/mihawk.cpp src/lsfg/bridge.cpp src/lsfg/runtime.cpp
    src/lsfg/lsfg_alpha.cpp src/lsfg/lsfg_beta.cpp src/lsfg/lsfg_gamma.cpp
    src/lsfg/lsfg_delta.cpp src/lsfg/lsfg_chain.cpp src/lsfg/lsfg_common.cpp
    src/lsfg/lsfg_generate.cpp src/lsfg/lsfg_mipmaps.cpp
    ${MH}/src/fg_common.cpp ${MH}/src/fg_neural.cpp
    ${MH}/src/fg_splat.cpp ${MH}/src/fg_vulkan.cpp)
  target_include_directories(xc_framegen PUBLIC ${VK_INCLUDE} PRIVATE ${MIHAWK_ROOT} ${MH}/include)
  target_link_libraries(xc_framegen PUBLIC xc_pacing)
endif()
