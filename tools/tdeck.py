#!/usr/bin/env python3
"""Talk to the T-Deck's developer console over USB serial.

  tools/tdeck.py shot out.png        screenshot of the panel
  tools/tdeck.py cmd "open messages" any console command (key, type, tap, open, home, info, reboot)
"""
import base64, os, sys, termios, time, zlib, struct

PORT = os.environ.get("TDECK_PORT", "/dev/ttyACM0")

def open_port():
    fd = os.open(PORT, os.O_RDWR | os.O_NOCTTY)
    attrs = termios.tcgetattr(fd)
    attrs[0] = 0; attrs[1] = 0; attrs[3] = 0
    attrs[2] = termios.CS8 | termios.CREAD | termios.CLOCAL
    attrs[4] = attrs[5] = termios.B115200
    attrs[6][termios.VMIN] = 0; attrs[6][termios.VTIME] = 1
    termios.tcsetattr(fd, termios.TCSANOW, attrs)
    return fd

def lines(fd, timeout):
    buf, end = b"", time.time() + timeout
    while time.time() < end:
        chunk = os.read(fd, 65536)
        if not chunk:
            continue
        buf += chunk
        while b"\n" in buf:
            line, buf = buf.split(b"\n", 1)
            yield line.rstrip(b"\r").decode("utf-8", "replace")

def send(fd, cmd):
    os.write(fd, cmd.encode() + b"\n")

def png(path, w, h, rgb565):
    rows = b""
    for y in range(h):
        row = bytearray([0])
        for x in range(w):
            hi, lo = rgb565[(y * w + x) * 2], rgb565[(y * w + x) * 2 + 1]
            c = lo | hi << 8  # panel order is big-endian after writePixels; the copy is LVGL's native order
            c = hi | lo << 8
            row += bytes(((c >> 11) * 255 // 31, ((c >> 5) & 63) * 255 // 63, (c & 31) * 255 // 31))
        rows += row
    def chunk(t, d):
        return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d) & 0xffffffff)
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
                + chunk(b"IDAT", zlib.compress(rows, 6)) + chunk(b"IEND", b""))

def main():
    fd = open_port()
    if sys.argv[1] == "shot":
        send(fd, "shot")
        data, w, h, grab = [], 0, 0, False
        for line in lines(fd, 20):
            if line.startswith("@@SHOT"):
                _, w, h, _ = line.split(); w, h, grab = int(w), int(h), True
            elif line == "@@END":
                break
            elif grab:
                data.append(line)
        raw = base64.b64decode("".join(data))
        png(sys.argv[2], w, h, raw)
        print(sys.argv[2])
    elif sys.argv[1] == "cmd":
        send(fd, sys.argv[2])
        for line in lines(fd, 3):
            print(line)
            if line.startswith("@@OK") or line.startswith("@@ERR"):
                break
    elif sys.argv[1] == "log":
        for line in lines(fd, float(sys.argv[2]) if len(sys.argv) > 2 else 10):
            print(line, flush=True)

if __name__ == "__main__":
    main()
