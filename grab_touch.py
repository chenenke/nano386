import sys, time, serial

port = sys.argv[1] if len(sys.argv) > 1 else "COM4"
secs = int(sys.argv[2]) if len(sys.argv) > 2 else 30
out = sys.argv[3] if len(sys.argv) > 3 else r"D:\hardware\esp32p4nano\B\serial_touch_stretch.log"

s = serial.Serial(port, 115200, timeout=0.2, dsrdtr=False, rtscts=False)
s.dtr = False
s.rts = False
t0 = time.time()
with open(out, "wb") as f:
    while time.time() - t0 < secs:
        data = s.read(4096)
        if data:
            f.write(data)
            f.flush()
            try:
                print(data.decode("utf-8", "replace"), end="")
            except Exception:
                pass
s.close()
