# 固定到 Savage Wind 已使用的版本。支持通过 BC7ENC_ROOT 指向现有目录。
set(rev b9438627eef73a1157e84201b6fa6eb2ffd6d9f0)
set(bc "$ENV{BC7ENC_ROOT}")
if(NOT bc)
    set(bc "${CMAKE_CURRENT_BINARY_DIR}/bc7enc_rdo-${rev}")
    if(NOT EXISTS "${bc}/bc7enc.cpp")
        file(DOWNLOAD "https://codeload.github.com/richgel999/bc7enc_rdo/tar.gz/${rev}"
            "${bc}.tar.gz" EXPECTED_HASH SHA256=bbb33d1dbb6178a3a2c044956c3cc0b8ea9fc2f2903824379dd86f87d53b64c6)
        file(ARCHIVE_EXTRACT INPUT "${bc}.tar.gz" DESTINATION "${CMAKE_CURRENT_BINARY_DIR}")
    endif()
endif()
file(SHA256 "${bc}/bc7enc.h" bc_h)
file(SHA256 "${bc}/bc7enc.cpp" bc_cpp)
file(SHA256 "${bc}/LICENSE" bc_license)
if(NOT bc_h STREQUAL "f40f4a956ed6a8845b7909e83831de09512424408b32ca29551bf49aee2fecf6"
    OR NOT bc_cpp STREQUAL "b90444a091530a13c61fa6375583fcc9bc9ca47e474fd71f818876de68c1b581"
    OR NOT bc_license STREQUAL "b3e843763e8d3bdeb0f469ecd4107fc32b5fa27ebee1af10d2066bc339292800")
    message(FATAL_ERROR "BC7 编码器版本不匹配")
endif()
configure_file("${bc}/LICENSE" "${CMAKE_CURRENT_BINARY_DIR}/BC7ENC-LICENSE.txt" COPYONLY)
target_sources(xc_engine PRIVATE buttons.cpp "${bc}/bc7enc.cpp")
set_source_files_properties(buttons.cpp PROPERTIES INCLUDE_DIRECTORIES "${bc}")
set_source_files_properties("${bc}/bc7enc.cpp" PROPERTIES COMPILE_OPTIONS "-fno-strict-aliasing;-ffile-prefix-map=${bc}=bc7enc")
