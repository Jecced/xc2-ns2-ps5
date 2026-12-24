# 与移植版 C 代码共用同一份 dav1d。NASM 使用 ELF64 的 SysV 调用约定。
# 各指令集由上游的 CPU 和操作系统能力检测选择，避免在通用路径强制高阶指令。
find_program(XC_NASM nasm REQUIRED)
target_compile_definitions(xc_dav1d PRIVATE NXRT_DAV1D_ASM=1)
target_sources(xc_dav1d PRIVATE "${dav}/src/x86/cpu.c")
file(GLOB asm_inputs CONFIGURE_DEPENDS "${dav}/src/x86/*.asm")
list(FILTER asm_inputs EXCLUDE REGEX "/filmgrain_common[.]asm$")
foreach(input IN LISTS asm_inputs)
    get_filename_component(name "${input}" NAME_WE)
    set(obj "${CMAKE_CURRENT_BINARY_DIR}/dav1d_${name}.o")
    add_custom_command(OUTPUT "${obj}"
        COMMAND "${XC_NASM}" -f elf64 "-I${dav}/config/" "-I${dav}/" "-I${dav}/src/"
                -MD "${obj}.d" -o "${obj}" "${input}"
        DEPENDS "${input}" DEPFILE "${obj}.d" VERBATIM)
    set_source_files_properties("${obj}" PROPERTIES EXTERNAL_OBJECT TRUE GENERATED TRUE)
    target_sources(xc_dav1d PRIVATE "${obj}")
endforeach()
