#!/usr/bin/env python3
"""Save what the LCD is showing as PNGs, read over serial.

  ~/.platformio/penv/bin/python tools/screenshot.py PREFIX [KEYS] [PORT]

KEYS are the serial commands to send (listed in src/main.cpp), default
"1s2s3s4s5s6s7s" (every page). Each "s" saves PREFIX-1.png, PREFIX-2.png, ...; a "."
waits one second. Opening the port resets the board, so this first waits until the
weather and aurora data have been fetched.
"""
import struct
import sys
import time
import zlib

import serial

prefix = sys.argv[1]
keys = sys.argv[2] if len(sys.argv) > 2 else "1s2s3s4s5s6s7s"
port = sys.argv[3] if len(sys.argv) > 3 else "/dev/ttyUSB0"


def wait_for(s, text, seconds):
    deadline = time.time() + seconds
    while time.time() < deadline:
        line = s.readline().decode(errors="replace").strip()
        if line.startswith(text):
            return line
    return None


def chunk(kind, data):
    crc = zlib.crc32(kind + data)
    return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", crc)


def save_frame(s, path):
    head = wait_for(s, "FRAME ", 5)
    if not head:
        sys.exit("no frame received")
    w, h = map(int, head.split()[1:])
    raw = bytearray()
    for y in range(h):
        line = s.readline().decode(errors="replace").strip()
        raw.append(0)
        count = 0
        for run in line.split():
            p, n = (int(v, 16) for v in run.split("*"))
            rgb = bytes(((p >> 11) * 255 // 31, (p >> 5 & 63) * 255 // 63, (p & 31) * 255 // 31))
            raw += rgb * n
            count += n
        if count != w:
            sys.exit(f"bad row {y}: {line[:60]!r}")
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n"
                + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
                + chunk(b"IDAT", zlib.compress(bytes(raw))) + chunk(b"IEND", b""))
    print("saved", path)


s = serial.Serial()
s.port, s.baudrate, s.timeout = port, 115200, 2
s.dtr = s.rts = False
s.open()
if not wait_for(s, "NET: ready", 40):
    print("no online data yet, capturing anyway")
shots = 0
for k in keys:
    if k == ".":
        time.sleep(1)
        continue
    s.write(k.encode())
    if k == "s":
        shots += 1
        save_frame(s, f"{prefix}-{shots}.png")
    else:
        time.sleep(0.3)
