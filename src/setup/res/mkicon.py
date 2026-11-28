#!/usr/bin/env python3
"""Generates Setup's icon (python3 src/setup/res/mkicon.py).

Writes setup.ico next to this script: a 32x32 16-colour icon showing a
floppy disk dropping into an open box, shaded in the style of Windows 3.x
icons.  The generated file is committed; rerun after changing the art.
"""
import os
import struct

OUT = os.path.dirname(os.path.abspath(__file__))
VGA = [(0, 0, 0), (128, 0, 0), (0, 128, 0), (128, 128, 0),
       (0, 0, 128), (128, 0, 128), (0, 128, 128), (128, 128, 128),
       (192, 192, 192), (255, 0, 0), (0, 255, 0), (255, 255, 0),
       (0, 0, 255), (255, 0, 255), (0, 255, 255), (255, 255, 255)]
K, DRED, DGRN, OLIVE, NAVY, PURP, TEAL, GRAY, SILV, RED, LIME, YEL, BLUE, MAG, CYAN, WHT = range(16)
T = None
N = 32
px = [[T] * N for _ in range(N)]


def put(x, y, c):
    if 0 <= x < N and 0 <= y < N:
        px[y][x] = c


def rect(x0, y0, x1, y1, c):
    for y in range(y0, y1 + 1):
        for x in range(x0, x1 + 1):
            put(x, y, c)


def frame(x0, y0, x1, y1, c):
    for x in range(x0, x1 + 1):
        put(x, y0, c)
        put(x, y1, c)
    for y in range(y0, y1 + 1):
        put(x0, y, c)
        put(x1, y, c)


def poly(pts, c):
    for y in range(N):
        yc = y + 0.5
        xs = []
        for i in range(len(pts)):
            (x0, y0), (x1, y1) = pts[i], pts[(i + 1) % len(pts)]
            if (y0 <= yc < y1) or (y1 <= yc < y0):
                xs.append(x0 + (yc - y0) * (x1 - x0) / (y1 - y0))
        xs.sort()
        for a, b in zip(xs[::2], xs[1::2]):
            for x in range(int(round(a)), int(round(b))):
                put(x, y, c)


# box: back flaps, body, front
poly([(3, 17), (9, 13), (23, 13), (29, 17)], OLIVE)
rect(4, 18, 27, 30, YEL)
rect(4, 18, 6, 30, OLIVE)
rect(25, 18, 27, 30, OLIVE)
frame(3, 17, 28, 31, K)
poly([(3, 17), (0, 22), (5, 22), (8, 17)], YEL)      # left flap
poly([(28, 17), (31, 22), (26, 22), (23, 17)], YEL)  # right flap
for x in range(9, 23):
    put(x, 24, OLIVE)

# floppy disk, half inside the box
rect(9, 1, 22, 17, NAVY)
rect(10, 2, 21, 16, BLUE)
rect(12, 2, 19, 7, SILV)
rect(16, 3, 18, 6, GRAY)
rect(11, 10, 20, 16, WHT)
for y in (12, 14):
    for x in range(12, 20):
        put(x, y, SILV)
frame(9, 1, 22, 17, K)
put(22, 1, T)
put(21, 1, K)
put(22, 2, K)
# box front edge in front of the disk
rect(4, 18, 27, 18, OLIVE)
frame(3, 17, 28, 17, K)
for x in range(4, 28):
    put(x, 18, YEL if 9 <= x <= 22 else OLIVE)


def table(colors):
    return b''.join(struct.pack('<BBBB', b, g, r, 0) for r, g, b in colors)


def rows(p, bpp):
    out = b''
    for row in reversed(p):
        bits = 0
        n = 0
        line = b''
        for v in row:
            bits = (bits << bpp) | v
            n += bpp
            if n == 8:
                line += bytes([bits])
                bits = n = 0
        while len(line) % 4:
            line += b'\0'
        out += line
    return out


xor = [[0 if v is T else v for v in r] for r in px]
andm = [[1 if v is T else 0 for v in r] for r in px]
image = (struct.pack('<IiiHHIIiiII', 40, N, N * 2, 1, 4, 0, 0, 0, 0, 0, 0)
         + table(VGA) + rows(xor, 4) + rows(andm, 1))
entry = struct.pack('<BBBBHHII', N, N, 16, 0, 1, 4, len(image), 22)
with open(os.path.join(OUT, 'setup.ico'), 'wb') as f:
    f.write(struct.pack('<HHH', 0, 1, 1) + entry + image)
