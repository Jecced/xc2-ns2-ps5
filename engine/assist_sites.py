"""核对增强版 3.0.1 的结算逻辑，向本机转换器提供指令前回调。"""
import hashlib
import re
import struct

EXPECTED = {
    0x33C5DC: "b19bcbd0f401b83f34af4c75a017d2de8b2ab574054422cf8b94d3c9092bf8ab",
    0x33D038: "b0cbfd34d868804a47e85d6ff79646c9efc97165c1ad59fefbae57804316b5db",
    0x5FE180: "7f958bd76c359d87820fa2b6b73f954806e53aa90dd5804712e81fce8748eb38",
    0x33ED24: "33a5e6e91359a44c92e1c491a899a43d926a363ebc20bb7151cd14f903b471ec",
    0x296788: "bfb3dd675b36d431d8d5f1557b950e02cc81a2f2f831f86c2c4e0a95ff6903a1",
    0x2E0548: "2edc827549ed568955576cedb9f5b288b4ba3addca933eaf19b248bc2ea69833",
}


def prepare(main, sites, base):
    data = main.read_bytes()
    if (base != 0x7100000000 or data[:4] != b"NSO0" or
            data[64:84].hex() != "8bef68ed1eebc24bf7278040e63b83f6e417e2e2"):
        raise ValueError("内置辅助只适用于增强版 3.0.1")
    offset, start, size = struct.unpack_from("<III", data, 16)
    if start or size != 12516928:
        raise ValueError("主模块代码区布局不匹配")
    if data[12] & 1:
        import lz4.block
        length, = struct.unpack_from("<I", data, 96)
        code = lz4.block.decompress(data[offset:offset+length], uncompressed_size=size)
    else:
        code = data[offset:offset+size]
    for pos, expected in EXPECTED.items():
        if hashlib.sha256(code[pos-16:pos+20]).hexdigest() != expected:
            raise ValueError(f"结算位置变化 {pos:x}")
    with sites.open("a", encoding="utf-8", newline="\n") as f:
        f.write("\n" + "".join(f"inline {base+pos:x}\n" for pos in EXPECTED))


def verify(target, base):
    seen = {base+pos: 0 for pos in EXPECTED}
    for path in target.glob("c_*.cpp"):
        for match in re.finditer(rb"nx_site_inline\(c, 0x([\da-fA-F]+)ULL\)", path.read_bytes()):
            address = int(match[1], 16)
            if address in seen:
                seen[address] += 1
    if any(n != 1 for n in seen.values()):
        raise ValueError(f"内置辅助回调数量异常 {seen}")
    with (target / "module_main.cpp").open("a", encoding="utf-8", newline="\n") as f:
        f.write('\nextern "C" unsigned xc2_assist_sites_301_v2() { return 6; }\n')
