/* SPDX-License-Identifier: GPL-3.0-or-later */
/* 仅训练版保留完整的 LLVM 插桩节。计数器地址相对于各自的数据记录。 */
SECTIONS {
    __llvm_prf_cnts : ALIGN(8) {
        HIDDEN(__start___llvm_prf_cnts = .);
        KEEP(*(__llvm_prf_cnts))
        HIDDEN(__stop___llvm_prf_cnts = .);
    } : data
    __llvm_prf_data : ALIGN(8) {
        HIDDEN(__start___llvm_prf_data = .);
        KEEP(*(__llvm_prf_data))
        HIDDEN(__stop___llvm_prf_data = .);
    } : data
} INSERT AFTER .data;
SECTIONS {
    __llvm_prf_names : {
        HIDDEN(__start___llvm_prf_names = .);
        KEEP(*(__llvm_prf_names))
        HIDDEN(__stop___llvm_prf_names = .);
    } : ro
} INSERT AFTER .rodata;
