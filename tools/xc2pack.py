#!/usr/bin/env python3
"""直接从 XC2 3.0.1 NUP 生成分块包。Python 3.14+，只使用标准库。"""
import argparse
from compression import zstd
from concurrent.futures import ThreadPoolExecutor
import hashlib
import os
from pathlib import Path
import struct
import time
import zlib

BLOCK = 256 << 10
HEADER = struct.Struct("<4sIIIQQ")
ROW = struct.Struct("<QII")
MIB = 1 << 20


def require(ok, message):
    if not ok:
        raise ValueError(message)


def take(f, size):
    data = f.read(size)
    require(len(data) == size, "输入截断")
    return data


def directory(src):
    head = bytearray(take(src, 128))
    start, size = struct.unpack_from("<QQ", head, 8)
    total = os.fstat(src.fileno()).st_size
    require(head[:4] == b"NUP\x01" and start == 128 and 48 <= size <= 64*MIB
            and struct.unpack_from("<Q", head, 64)[0] == total, "不支持的原包头")
    toc = bytearray(take(src, size))
    require(toc[:4] == b"TOC\x01" and hashlib.sha256(toc).digest() == head[24:56], "目录摘要不符")
    count, dirs, files, pool, strings = struct.unpack_from("<IQQQQ", toc, 4)
    table = 48 + 64*count + 24*dirs
    require(table + files*80 <= pool and pool+strings <= size and files <= 500000, "目录越界")
    require(any(struct.unpack_from("<Q", toc, i)[0] == 0x0400E95004038001
                and struct.unpack_from("<I", toc, i+20)[0] == 1114112
                for i in range(48, 48+64*count, 64)), "仅支持增强版 3.0.1")
    entries = []
    targets = []
    for pos in range(table, table+files*80, 80):
        base, length, raw, off, stored = struct.unpack_from("<IIQQQ", toc, pos)
        require(base+length <= strings and off+stored <= total and (not stored or off >= start+size),
                "条目越界")
        entries.append((pos, off, stored))
        if toc[pool+base:pool+base+length] == b"bf2.ard":
            require(toc[pos+64] == 1 and 0 < raw <= 64 << 30 and stored, "主归档格式异常")
            targets.append((pos, off, stored, raw))
    require(len(targets) == 1, "主归档必须唯一")
    target, offset, stored, raw = targets[0]
    require(all(p == target or not n or a+n <= offset or a >= offset+stored
                for p, a, n in entries), "主归档与其他条目重叠")
    return head, toc, entries, targets[0], total


def blocks(src, stored, raw):
    dec = zstd.ZstdDecompressor(options={zstd.DecompressionParameter.window_log_max: 23})
    buf = bytearray()
    while not dec.eof:
        data = b""
        if dec.needs_input:
            require(stored > 0, "主归档截断")
            data = take(src, min(MIB, stored))
            stored -= len(data)
        buf.extend(dec.decompress(data, BLOCK-len(buf)))
        if len(buf) == BLOCK or (dec.eof and buf):
            raw -= len(buf)
            require(raw >= 0, "主归档展开越界")
            yield bytes(buf)
            buf.clear()
    require(not stored and not dec.unused_data and not raw, "主归档长度不符")


def encode(data):
    packed = zstd.compress(data, level=3)
    return data, packed if len(packed) < len(data) else data


def transfer(src, dst, size, check=False):
    while size:
        buf = take(src, min(8*MIB, size))
        if check:
            require(take(dst, len(buf)) == buf, "未改动区间比对失败")
        else:
            dst.write(buf)
        size -= len(buf)


def convert(src, dst, jobs):
    head, toc, entries, (target, off, stored, raw), total = directory(src)
    start = src.tell()
    dst.seek(start)
    transfer(src, dst, off-start)
    count = (raw+BLOCK-1)//BLOCK
    dst.seek(HEADER.size+count*ROW.size, 1)
    table = bytearray()
    sha = hashlib.sha256()
    plain = 0
    with ThreadPoolExecutor(jobs) as pool:
        for data, payload in pool.map(encode, blocks(src, stored, raw), buffersize=jobs*4):
            sha.update(data)
            plain += len(data) == len(payload)
            table.extend(ROW.pack(dst.tell()-off, len(payload), zlib.crc32(data)))
            dst.write(payload)
    expected = toc[target+32:target+64]
    require(sha.digest() == expected and len(table) == count*ROW.size, "主归档源数据校验失败")
    length = dst.tell()-off
    header = HEADER.pack(b"XCB1", BLOCK, count, zlib.crc32(table), raw, length)
    print(f"主归档完成，共 {count} 块，原样存储 {plain} 块，共 {length} 字节", flush=True)
    transfer(src, dst, total-off-stored)
    size = dst.tell()
    # 保持其余数据区逐字节不变，只调整主归档之后的物理偏移。
    for p, a, n in entries:
        if a >= off+stored:
            struct.pack_into("<Q", toc, p+16, a+length-stored)
    struct.pack_into("<Q", toc, target+24, length)
    toc[target+64] = 2
    head[:4] = b"XCP\x01"
    head[24:56] = hashlib.sha256(toc).digest()
    struct.pack_into("<Q", head, 64, size)
    # 新格式在预留字段中另存目录 CRC，供运行时快速检查。
    struct.pack_into("<I", head, 96, zlib.crc32(toc))
    dst.seek(0)
    dst.write(head)
    dst.write(toc)
    dst.seek(off)
    dst.write(header)
    dst.write(table)
    dst.flush()
    os.fsync(dst.fileno())
    print(f"写入 {size} 字节，开始回读", flush=True)
    dst.seek(0)
    require(take(dst, 128) == head and take(dst, len(toc)) == toc, "目录回读失败")
    src.seek(start)
    transfer(src, dst, off-start, True)
    require(take(dst, HEADER.size) == header and take(dst, len(table)) == table, "分块索引回读失败")
    sha = hashlib.sha256()
    for i, (at, n, crc) in enumerate(ROW.iter_unpack(table)):
        require(dst.tell() == off+at, "分块偏移错误")
        original = min(BLOCK, raw-i*BLOCK)
        payload = take(dst, n)
        data = payload if n == original else zstd.decompress(payload)
        require(len(data) == original and zlib.crc32(data) == crc, "分块回读失败")
        sha.update(data)
    require(sha.digest() == expected and dst.tell() == off+length, "主归档回读摘要不符")
    src.seek(off+stored)
    transfer(src, dst, total-off-stored, True)
    require(not src.read(1) and not dst.read(1), "包长度发生变化")


def build(source, output, jobs):
    require(output.suffix == ".xc2pack" and not output.exists(), "输出须为全新的 .xc2pack")
    require(1 <= jobs <= 32, "线程数须在 1 至 32 之间")
    tmp = output.with_suffix(".xc2pack.partial")
    with source.open("rb") as src, tmp.open("x+b", buffering=4*MIB) as dst:
        try:
            convert(src, dst, jobs)
        except BaseException:
            dst.close()
            tmp.unlink()
            raise
    # 同一文件系统内无覆盖发布。即使在校验期间出现同名文件也不会替换它。
    os.link(tmp, output)
    tmp.unlink()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--jobs", type=int, default=8)
    args = parser.parse_args()
    begin = time.monotonic()
    build(args.source, args.output, args.jobs)
    print(f"全包回读通过，耗时 {time.monotonic()-begin:.1f} 秒")
