#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""不依赖 SDK 验证构建依赖审查和个人输入隔离。"""
from pathlib import Path
import sys
import tempfile
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/"tools"))
import build_inputs as inputs

with tempfile.TemporaryDirectory() as work, patch.dict("os.environ", {"XC_EXEFS": "dummy",
        "XC_DEVTOOLS": "1", "XC_CACHE": "dummy", "LSFG_CACHE": "dummy"}, clear=True):
    try:
        inputs.validate(Path(work))
    except ValueError as exc:
        for name in ("XC_EXEFS", "XC_CACHE", "LSFG_CACHE", "开发构建", "SW_SOURCE",
                     "PS5_PAYLOAD_SDK", "MIHAWK_ROOT", "XC_QEMU_PAUTH", "XC_ZSTD_ARCHIVE"):
            assert name in str(exc), name
    else:
        raise AssertionError("错误接受个人版输入")
    for p in (Path(work), inputs.ROOT / "nested-deps"):
        try:
            inputs.stage(Path(work), p)
        except ValueError:
            pass
        else:
            raise AssertionError("输出必须为仓库外的新目录")
print("已拒绝开发版、个人输入、缺失依赖及不安全构建路径")
