#!/usr/bin/env python3
"""Draws the extension icons (a monitor with a half sun / half moon) as PNGs, no dependencies."""
import math
import struct
import sys
import zlib
from pathlib import Path

ACCENT_TOP = (98, 92, 240)
ACCENT_BOTTOM = (64, 56, 196)
WHITE = (255, 255, 255)
SS = 4  # supersampling factor


def rounded_rect(x, y, x0, y0, x1, y1, r):
    if x < x0 or x > x1 or y < y0 or y > y1:
        return False
    cx = min(max(x, x0 + r), x1 - r)
    cy = min(max(y, y0 + r), y1 - r)
    return (x - cx) ** 2 + (y - cy) ** 2 <= r * r


def sample(u, v):
    """Colour (r, g, b, a) at normalised coordinates u, v in [0, 1]."""
    if not rounded_rect(u, v, 0.0, 0.0, 1.0, 1.0, 0.22):
        return (0, 0, 0, 0)
    t = v
    bg = tuple(int(ACCENT_TOP[i] * (1 - t) + ACCENT_BOTTOM[i] * t) for i in range(3))
    # monitor frame
    outer = rounded_rect(u, v, 0.17, 0.22, 0.83, 0.66, 0.06)
    inner = rounded_rect(u, v, 0.23, 0.28, 0.77, 0.60, 0.03)
    stand = 0.46 <= u <= 0.54 and 0.66 <= v <= 0.76
    base = rounded_rect(u, v, 0.33, 0.74, 0.67, 0.80, 0.03)
    if (outer and not inner) or stand or base:
        return (*WHITE, 255)
    if inner:
        # left half: sun disc, right half: crescent moon
        dx, dy = u - 0.5, v - 0.44
        d = math.hypot(dx, dy)
        if u < 0.5 and d < 0.10:
            return (255, 214, 102, 255)
        if u >= 0.5 and d < 0.10 and math.hypot(u - 0.545, v - 0.41) > 0.085:
            return (*WHITE, 255)
        return (*bg, 255)
    return (*bg, 255)


def render(size):
    rows = []
    for y in range(size):
        row = bytearray([0])
        for x in range(size):
            acc = [0, 0, 0, 0]
            for sy in range(SS):
                for sx in range(SS):
                    r, g, b, a = sample((x + (sx + 0.5) / SS) / size, (y + (sy + 0.5) / SS) / size)
                    acc[0] += r * a
                    acc[1] += g * a
                    acc[2] += b * a
                    acc[3] += a
            n = SS * SS
            alpha = acc[3] / n
            if acc[3]:
                row += bytes([int(acc[0] / acc[3]), int(acc[1] / acc[3]), int(acc[2] / acc[3]), int(alpha)])
            else:
                row += bytes([0, 0, 0, 0])
        rows.append(bytes(row))
    raw = b"".join(rows)

    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data) & 0xFFFFFFFF)

    return (
        b"\x89PNG\r\n\x1a\n"
        + chunk(b"IHDR", struct.pack(">IIBBBBB", size, size, 8, 6, 0, 0, 0))
        + chunk(b"IDAT", zlib.compress(raw, 9))
        + chunk(b"IEND", b"")
    )


def main(out_dir):
    out = Path(out_dir)
    out.mkdir(parents=True, exist_ok=True)
    for size in (16, 32, 48, 128):
        (out / f"icon{size}.png").write_bytes(render(size))
        print(f"wrote icon{size}.png")


if __name__ == "__main__":
    main(sys.argv[1] if len(sys.argv) > 1 else "extension/icons")
