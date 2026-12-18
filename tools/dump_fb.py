import serial, time, re, sys

PORT = "COM6"
OUT = r"D:\hardware\esp32p4nano\B_w700_7c\fb.bin"

s = serial.Serial(PORT, 115200, timeout=0.05)


def drain(sec=3):
    t = time.time()
    last = time.time()
    while time.time() - t < sec:
        if s.in_waiting:
            s.read(s.in_waiting)
            last = time.time()
        elif time.time() - last > 0.8:
            break
        time.sleep(0.02)


def send_wait(cmd, key, timeout=10):
    drain(1)
    t = time.time()
    last = 0
    buf = bytearray()
    while time.time() - t < timeout:
        if s.in_waiting:
            d = s.read(s.in_waiting)
            buf += d
            if key in buf.decode("utf-8", "replace"):
                return True
        if time.time() - last > 0.6:
            s.write((cmd + "\n").encode())
            last = time.time()
        time.sleep(0.02)
    return False


print("alive:", send_wait("S", "hz", 6) or send_wait("S", "psram", 6), flush=True)
print("fps1:", send_wait("fps 1", "screen refresh", 8), flush=True)

drain(2)
s.write(b"P\n")
buf = bytearray()
state = "header"
hdr_end = 0
n = 0
t0 = time.time()
lastprog = time.time()
while time.time() - t0 < 330:
    if s.in_waiting:
        buf += s.read(s.in_waiting)
        lastprog = time.time()
    if state == "header":
        m = re.search(rb"FB (\d+) (\d+) (\d+)", bytes(buf))
        if m:
            hdr_end = m.end()
            # skip trailing \r\n if present
            while hdr_end < len(buf) and buf[hdr_end] in (10, 13):
                hdr_end += 1
            n = int(m.group(3))
            print("HDR n=", n, "hdr_end=", hdr_end, flush=True)
            state = "data"
    if state == "data" and len(buf) - hdr_end >= n:
        data = bytes(buf[hdr_end:hdr_end + n])
        open(OUT, "wb").write(data)
        print("SAVED", len(data), flush=True)
        break
    if time.time() - lastprog > 30:
        print("progress", (len(buf) - hdr_end) if state == "data" else "no-hdr", "/", n, flush=True)
        lastprog = time.time()
    time.sleep(0.01)
else:
    print("TIMEOUT state=", state, "got=", len(buf) - hdr_end, flush=True)
    open(r"D:\hardware\esp32p4nano\B_w700_7c\fb_raw_capture.bin", "wb").write(bytes(buf))
    print("saved raw capture, head:", repr(bytes(buf)[:120]), flush=True)
s.close()
