#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""只用合成数据检查组合清单的边界。"""
import struct
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from pipeline_recipes import generate, HEADER, STRIDE, merge


class Recipes(unittest.TestCase):
    def setUp(self):
        self.header = HEADER.pack(b"NXPKEYS2", 280, 0)
        self.row = bytearray(STRIDE)
        struct.pack_into("<QQ", self.row, 0, 7, 8)
        struct.pack_into("<I", self.row, 32+44, 1)

    def test_merge(self):
        a = self.header + self.row
        b = bytearray(a)
        b[16+32+196] = 1
        self.assertEqual(merge([a, b, a], {7, 8}), generate(a + b[16:], {7, 8}))
        with self.assertRaises(ValueError):
            merge([a, b[:-1]], {7, 8})
        with self.assertRaises(ValueError):
            merge([], {7, 8})

    def test_duplicates(self):
        data = self.header + self.row
        self.assertEqual(generate(data, {7, 8}), generate(data+self.row, {7, 8}))
        with self.assertRaises(ValueError):
            generate(data, {7})

    def test_over_1024(self):
        rows = [struct.pack("<Q", n)+self.row[8:] for n in range(1, 1501)]
        out = generate(self.header+b"".join(rows), set(range(1, 1501)))
        self.assertEqual(out.count("{{0x"), 1500)

    def test_boundaries(self):
        data = self.header + self.row
        for bad in (data[:-1], data+b"x", b"!" + data[1:], self.header):
            with self.assertRaises(ValueError):
                generate(bad, {7, 8})
        for i in (0, 32+32, 32+48, 32+52, 32+180, 32+196, 32+260, 311):
            bad = bytearray(data)
            bad[16+i] = 255
            with self.assertRaises(ValueError):
                generate(bad, {7, 8})


if __name__ == "__main__":
    unittest.main()
