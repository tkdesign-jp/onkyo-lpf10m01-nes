"""撮った PPM を PNG にする道具(標準のライブラリだけ)。2026-11-29。
  sheet <出力.png> <ppm>…   : 256x240 を 4 列に並べた 1 枚(選ぶため)
  frame <出力.png> <ppm>    : フォトフレームの画面と同じ形(1024x600。真ん中の 768x600 に、横 3 倍・縦 2.5 倍で描く。左右は黒)
  osd   <出力.png> <vyuy.bin> : OSD の面(1024x600、VYUY)を PNG にする
"""
import struct
import sys
import zlib


def read_ppm(p):
    d = open(p, "rb").read()
    parts = d.split(b"\n", 3)
    w, h = map(int, parts[1].split())
    return w, h, parts[3]


def write_png(path, w, h, rgb):
    raw = b"".join(b"\0" + rgb[y * w * 3:(y + 1) * w * 3] for y in range(h))

    def chunk(t, data):
        return struct.pack(">I", len(data)) + t + data + struct.pack(">I", zlib.crc32(t + data) & 0xFFFFFFFF)

    png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
    png += chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b"")
    open(path, "wb").write(png)


def sheet(out, files):
    cols = 4
    rows = (len(files) + cols - 1) // cols
    W, H = 256 * cols, 240 * rows
    img = bytearray(W * H * 3)
    for k, p in enumerate(files):
        w, h, px = read_ppm(p)
        ox, oy = (k % cols) * 256, (k // cols) * 240
        for y in range(h):
            img[((oy + y) * W + ox) * 3:((oy + y) * W + ox + w) * 3] = px[y * w * 3:(y + 1) * w * 3]
    write_png(out, W, H, bytes(img))


def frame(out, p):
    w, h, px = read_ppm(p)
    W, H = 1024, 600
    img = bytearray(W * H * 3)
    for y in range(H):
        sy = y * 2 // 5
        row = px[sy * w * 3:(sy + 1) * w * 3]
        line = bytearray()
        for x in range(w):
            line += row[x * 3:x * 3 + 3] * 3
        o = (y * W + 128) * 3
        img[o:o + 768 * 3] = line
    write_png(out, W, H, bytes(img))


def clamp(v):
    return 0 if v < 0 else 255 if v > 255 else int(v)


def osd(out, p):
    d = open(p, "rb").read()
    W, H = 1024, 600
    img = bytearray(W * H * 3)
    for i in range(W * H // 2):
        v, y0, u, y1 = d[i * 4], d[i * 4 + 1], d[i * 4 + 2], d[i * 4 + 3]
        for k, yy in enumerate((y0, y1)):
            c = 1.164 * (yy - 16)
            r = clamp(c + 1.596 * (v - 128))
            g = clamp(c - 0.813 * (v - 128) - 0.391 * (u - 128))
            b = clamp(c + 2.018 * (u - 128))
            o = (i * 2 + k) * 3
            img[o:o + 3] = bytes((r, g, b))
    write_png(out, W, H, bytes(img))


cmd = sys.argv[1]
if cmd == "sheet":
    sheet(sys.argv[2], sys.argv[3:])
elif cmd == "frame":
    frame(sys.argv[2], sys.argv[3])
elif cmd == "osd":
    osd(sys.argv[2], sys.argv[3])
