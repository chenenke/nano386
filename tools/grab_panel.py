#!/usr/bin/env python3
"""Grab the ESP32-P4-NANO's 800x1280 panel framebuffer over serial as a PNG.

Diagnostic only: shows what the PPA actually wrote into the DPI framebuffer,
independent of whether the DSI link renders it correctly on the glass.

    python3 tools/grab_panel.py [out.png] [--port COM6]
"""
import re
import sys
import time

import numpy as np
from PIL import Image

sys.path.insert(0, "D:/hardware/esp32p4nano/A/tools")
from console import open_port

port = "COM6"
for i, a in enumerate(sys.argv):
    if a == "--port" and i + 1 < len(sys.argv):
        port = sys.argv[i + 1]
out = next((a for a in sys.argv[1:] if a.endswith(".png")),
           "D:/hardware/esp32p4nano/A/release/panel_fb.png")

s = open_port(port)
s.timeout = 0.05
s.write(b"fps 0\n")           # pause redraw so the guest does not starve the UART
time.sleep(0.8)
s.reset_input_buffer()
s.write(b"P\n")

line = None
end = time.monotonic() + 20
while time.monotonic() < end:
    l = s.readline().decode(errors="replace").strip()
    if l.startswith("FB "):
        line = l
        break
if not line:
    raise SystemExit("no FB header from the firmware")
m = re.fullmatch(r"FB (\d+) (\d+) (\d+)", line)
if not m:
    raise SystemExit(f"bad header: {line}")
w, h, n = map(int, m.groups())
print(f"FB {w}x{h}, {n} bytes", flush=True)

data = bytearray()
last = time.monotonic()
deadline = time.monotonic() + 480
while len(data) < n and time.monotonic() < deadline:
    got = s.read(min(8192, n - len(data)))
    if got:
        data.extend(got)
        last = time.monotonic()
    elif time.monotonic() - last > 30:
        break
    else:
        time.sleep(0.003)
print(f"got {len(data)}/{n} bytes", flush=True)
if len(data) != n:
    raise SystemExit("incomplete transfer")

px = np.frombuffer(bytes(data), "<u2").reshape(h, w)
r, g, b = px >> 11, (px >> 5) & 63, px & 31
rgb = np.stack([r << 3 | r >> 2, g << 2 | g >> 4, b << 3 | b >> 2], axis=2).astype(np.uint8)
Image.fromarray(rgb).save(out)
Image.fromarray(np.rot90(rgb, 1)).save(out.replace(".png", "_landscape.png"))
print(f"saved {out} (+ _landscape.png)", flush=True)
