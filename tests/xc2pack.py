"""合成原包覆盖转换、摘要、尾块、越界与输出隔离。"""
from compression import zstd
import hashlib
from pathlib import Path
import struct
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import xc2pack as xp


def fixture():
    raw = bytes(xp.BLOCK+59)
    frame = zstd.compress(raw)
    toc = bytearray(48+64+2*80+14)
    struct.pack_into("<4sIQQQQ", toc, 0, b"TOC\1", 1, 0, 2, len(toc)-14, 14)
    struct.pack_into("<Q", toc, 48, 0x0400E95004038001)
    struct.pack_into("<I", toc, 68, 1114112)
    off = 128+len(toc)
    struct.pack_into("<IIQQQ", toc, 112, 0, 7, len(raw), off, len(frame))
    toc[144:176] = hashlib.sha256(raw).digest()
    toc[176] = 1
    struct.pack_into("<IIQQQ", toc, 192, 7, 7, 3, off+len(frame), 3)
    toc[-14:] = b"bf2.ardbf2.arh"
    h = bytearray(128)
    struct.pack_into("<4s4xQQ", h, 0, b"NUP\1", 128, len(toc))
    h[24:56] = hashlib.sha256(toc).digest()
    struct.pack_into("<Q", h, 64, off+len(frame)+3)
    return h+toc+frame+b"end"


class TestConversion(unittest.TestCase):
    def test_roundtrip(self):
        with tempfile.TemporaryDirectory() as d:
            src, dst = Path(d)/"input.nup", Path(d)/"new.xc2pack"
            original = fixture()
            src.write_bytes(original)
            xp.build(src, dst, 2)
            self.assertEqual(src.read_bytes(), original)
            result = dst.read_bytes()
            self.assertEqual(result[:4], b"XCP\1")
            self.assertEqual(result[-3:], b"end")
            self.assertEqual(struct.unpack_from("<Q", result, 128+192+16)[0], len(result)-3)
            with self.assertRaises(ValueError):
                xp.build(src, dst, 2)
            self.assertEqual(result, dst.read_bytes())

    def test_bad_input(self):
        with tempfile.TemporaryDirectory() as d:
            src, dst = Path(d)/"input.nup", Path(d)/"new.xc2pack"
            for pos in (0, 64, 128, -4):
                buf = fixture()
                buf[pos] ^= 1
                src.write_bytes(buf)
                with self.assertRaises((ValueError, zstd.ZstdError)):
                    xp.build(src, dst, 2)
                self.assertFalse(dst.exists())
                self.assertFalse(dst.with_suffix(".xc2pack.partial").exists())


if __name__ == "__main__":
    unittest.main()
