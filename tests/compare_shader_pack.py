# SPDX-License-Identifier: GPL-3.0-or-later
"""不依赖写入顺序和压缩级别，按资源标识比较解压后的每条程序。"""
from pathlib import Path
import hashlib
import struct
import sys
import zstandard


def programs(root):
    decoder = zstandard.ZstdDecompressor()
    data = (Path(root) / "spirv.preload.pack").read_bytes()
    magic, version, count, offset = struct.unpack_from("<8sIIQ", data)
    if (magic, version, count) != (b"NXSPACK1", 1, 12137) or offset < 32 or offset + 40 * count != len(data):
        raise ValueError("错误的着色器包头")
    result = {}
    for key, binding, start, size, raw in struct.iter_unpack("<16sQQII", data[offset:]):
        if key in result or not 32 <= start < start + size <= offset or not 20 <= raw <= 64 << 20:
            raise ValueError("着色器索引异常")
        code = decoder.decompress(data[start:start+size], max_output_size=raw, allow_extra_data=False)
        if len(code) != raw or code[:4] != b"\x03\x02\x23\x07":
            raise ValueError("解压后的程序异常")
        result[key] = (binding, hashlib.sha256(code).digest())
    return result


if __name__ == "__main__":
    a, b = map(programs, sys.argv[1:])
    if a != b:
        raise ValueError("着色器内容或绑定不一致")
    print(f"按编号核对 {len(a)} 个解压后程序与绑定，顺序差异 {sum(x != y for x, y in zip(a, b))} 项")
