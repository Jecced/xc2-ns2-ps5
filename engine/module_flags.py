# SPDX-License-Identifier: GPL-3.0-or-later
"""基线、训练和反馈构建共用的游戏模块编译选项。"""


def module_flags(include):
    return ["-std=c++20", "-I", include, "-DNX_NOESCAPE_CTX", "-DNX_INLINE_INDIRECT",
            "-DNDEBUG", "-Os", "-mfma", "-mcx16", "-fno-strict-aliasing", "-ffp-contract=off",
            "-fno-exceptions", "-fno-rtti", "-fno-asynchronous-unwind-tables", "-fno-unwind-tables",
            "-fvisibility=hidden", "-femulated-tls", "-Wno-everything"]
