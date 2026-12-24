// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <unistd.h>
#include <limits.h>
#include <cerrno>
// 仅供标题内的 libc++ 查询目录缓冲区。失败保持 POSIX 的无限制或未知语义。
extern "C" long __wrap_pathconf(const char*, int name) {
    if (name == _PC_PATH_MAX) return PATH_MAX;
    if (name == _PC_NAME_MAX) return NAME_MAX;
    errno = EINVAL;
    return -1;
}
