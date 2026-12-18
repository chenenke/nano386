import sys
from PIL import Image

BIN = r"D:\hardware\esp32p4nano\B_w700_7c\fb.bin"
OUT = r"D:\hardware\esp32p4nano\B_w700_7c\fb_dump.png"
W, H = 1024, 600

data = open(BIN, "rb").read()
print("bytes", len(data), "expect", W * H * 2)
if len(data) < W * H * 2:
    print("TOO SHORT")
    sys.exit(1)

img = Image.new("RGB", (W, H))
px = img.load()
for y in range(H):
    row = y * W * 2
    for x in range(W):
        v = data[row + x * 2] | (data[row + x * 2 + 1] << 8)
        r = (v >> 11) & 0x1F
        g = (v >> 5) & 0x3F
        b = v & 0x1F
        px[x, y] = (r * 255 // 31, g * 255 // 63, b * 255 // 31)
img.save(OUT)
print("saved", OUT)

# row brightness over the middle region (where the PC picture is)
c0, c1 = 130, 890
rows = []
for y in range(H):
    row = y * W * 2
    s = 0
    for x in range(c0, c1, 4):
        v = data[row + x * 2] | (data[row + x * 2 + 1] << 8)
        r = (v >> 11) & 0x1F
        g = (v >> 5) & 0x3F
        b = v & 0x1F
        s += r + g + b
    rows.append(s)

# find dark rows (near black) inside the picture band y=12..588
dark = [y for y in range(12, H - 12) if rows[y] < 30]
print("dark rows count:", len(dark))
if dark:
    print("first 40 dark rows:", dark[:40])
    # gaps between consecutive dark rows
    gaps = [dark[i + 1] - dark[i] for i in range(len(dark) - 1)]
    from collections import Counter
    print("common gaps:", Counter(gaps).most_common(8))
    # group consecutive dark rows
    groups = []
    st = dark[0]
    prev = dark[0]
    for y in dark[1:]:
        if y == prev + 1:
            prev = y
        else:
            groups.append((st, prev))
            st = prev = y
    groups.append((st, prev))
    print("dark row groups (start,end):", groups[:40])
