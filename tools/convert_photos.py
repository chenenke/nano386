#!/usr/bin/env python3
"""Convert a folder of photos into 1280x800 landscape PNGs for the P4 album.

Usage:
    python convert_photos.py <input_dir> <output_dir>

Requires Pillow:  pip install pillow
Copy the output PNGs to the root of a FAT32 TF card inside a folder named
`photos`, i.e. the card should look like:
    E:\\photos\\001.png
    E:\\photos\\002.png
"""
import sys
import os
from pathlib import Path

try:
    from PIL import Image
except ImportError:
    sys.exit("Pillow is required: pip install pillow")

W, H = 1280, 800


def convert_one(src: Path, dst: Path):
    img = Image.open(src).convert("RGB")
    # cover-crop to target aspect, then resize
    sw, sh = img.size
    target = W / H
    if sw / sh > target:
        nw = int(sh * target)
        x = (sw - nw) // 2
        img = img.crop((x, 0, x + nw, sh))
    else:
        nh = int(sw / target)
        y = (sh - nh) // 2
        img = img.crop((0, y, sw, y + nh))
    img = img.resize((W, H), Image.LANCZOS)
    img.save(dst, "PNG", optimize=True)
    print(f"{src.name} -> {dst.name}")


def main():
    if len(sys.argv) != 3:
        print(__doc__)
        sys.exit(1)
    src_dir, dst_dir = Path(sys.argv[1]), Path(sys.argv[2])
    if not src_dir.is_dir():
        sys.exit(f"not a directory: {src_dir}")
    dst_dir.mkdir(parents=True, exist_ok=True)

    index = 1
    for f in sorted(src_dir.iterdir()):
        if f.suffix.lower() not in (".jpg", ".jpeg", ".png", ".bmp", ".webp"):
            continue
        out = dst_dir / f"{index:03d}.png"
        convert_one(f, out)
        index += 1
    print(f"done: {index - 1} photos -> {dst_dir}")


if __name__ == "__main__":
    main()
