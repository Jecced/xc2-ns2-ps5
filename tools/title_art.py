#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""生成安装时的几何占位图。无第三方图片、商标、字体或系统依赖。"""
import struct
import zlib

SIZE = 512
SCALE = 4


def polygon(canvas, points, rgb):
    pts = [(x*SCALE, y*SCALE) for x, y in points]
    for y in range(min(y for x, y in pts), max(y for x, y in pts)):
        xs = []
        for (x0, y0), (x1, y1) in zip(pts, pts[1:] + pts[:1]):
            if y0 <= y < y1 or y1 <= y < y0:
                xs.append(x0 + ((y-y0)*2+1)*(x1-x0)//(2*(y1-y0)))
        edges = sorted(xs)
        for a, b in zip(edges[::2], edges[1::2]):
            canvas[y][a*3:b*3] = bytes(rgb) * (b-a)


def chunk(tag, data):
    return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag+data))


def render():
    pixels = []
    for y in range(SIZE):
        row = bytearray()
        for x in range(SIZE):
            blue = max(0, 159000-(x-32)**2-(y-58)**2)
            red = max(0, 146000-(x-490)**2-(y-484)**2)
            row.extend(bytes((9 + red//2900, 18 + blue//4850, 38 + blue//3100 + red//7000)) * SCALE)
        pixels.extend(row[:] for i in range(SCALE))
    # 两个偏移的薄菱形框与自绘 X2。
    for x, y, color in [(246, 245, (27, 74, 101)), (266, 265, (84, 48, 73))]:
        for radius in (206, 204):
            polygon(pixels, [(x, y-radius), (x+radius, y), (x, y+radius), (x-radius, y),
                             (x, y-radius), (x, y-radius+1), (x-radius+1, y),
                             (x, y+radius-1), (x+radius-1, y), (x, y-radius+1)], color)
    polygon(pixels, [(95,171), (154,171), (269,341), (209,341)], (16,163,209))
    polygon(pixels, [(152,340), (86,340), (214,171), (280,171)], (78,238,238))
    polygon(pixels, [(86,340), (152,340), (178,305)], (49,204,238))
    polygon(pixels, [(263,341), (209,341), (183,302), (211,265)], (5,95,156))
    polygon(pixels, [(299,171), (404,171), (429,195), (429,237), (325,302),
                     (426,302), (408,341), (266,341), (248,314), (248,300),
                     (380,218), (380,211), (269,211)], (246,248,255))
    polygon(pixels, [(325,302), (426,302), (408,341), (282,341)], (255,100,98))
    for x, y, r in [(258,96,7), (93,128,3), (441,133,2), (270,404,4), (393,390,3), (115,391,2)]:
        polygon(pixels, [(x,y-r*2), (x+1,y-1), (x+r,y), (x+1,y+1), (x,y+r*2),
                         (x-1,y+1), (x-r,y), (x-1,y-1)], (198,249,255))
    data = bytearray()
    for y in range(0, SIZE*SCALE, SCALE):
        rows = pixels[y:y+SCALE]
        data.append(0)
        for x in range(0, SIZE*SCALE*3, SCALE*3):
            for i in range(x, x+3):
                data.append((sum(sum(row[i:i+SCALE*3:3]) for row in rows) + 8)//16)
    header = struct.pack(">IIBBBBB", SIZE, SIZE, 8, 2, 0, 0, 0)
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header) +
            chunk(b"IDAT", zlib.compress(data, level=9)) + chunk(b"IEND", b""))
