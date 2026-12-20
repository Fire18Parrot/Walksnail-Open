#!/usr/bin/env python3
"""Make the goggles' boot splash (/local/usr/bin/start_logo.yuv).

Full-screen logo background colour, the Walksnail-Open logo, and white text to
its right; the logo+text group is centred on the 1920x1080 screen.

  mk-boot-splash.py OUT.yuv [--png PREVIEW.png] [--text "Walksnail Open"]

Format (read by the A7 RTOS, read_yuv_420_logo): planar I420, 1920x1080
visible, Y stride 2048, U and V stride 1024 (540 rows each) = 3317760 bytes,
same as the stock start_logo.yuv. Needs rsvg-convert, Pillow and numpy.
"""
import argparse
import os
import subprocess
import tempfile

import numpy as np
from PIL import Image, ImageDraw, ImageFont

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SVG = os.path.join(ROOT, "docs/images/logo/walksnail-open-logo.svg")
FONT = "/usr/share/fonts/noto/NotoSans-Bold.ttf"
W, H, YS, CS = 1920, 1080, 2048, 1024
BG = (0x12, 0x15, 0x1C)  # logo background (#12151c)


def render(text, logo_px=380, font_px=150, gap=70):
    img = Image.new("RGB", (W, H), BG)
    with tempfile.TemporaryDirectory() as td:
        p = os.path.join(td, "logo.png")
        subprocess.run(["rsvg-convert", "-w", str(logo_px), "-h", str(logo_px), "-o", p, SVG], check=True)
        logo = Image.open(p).convert("RGBA")
    font = ImageFont.truetype(FONT, font_px)
    d = ImageDraw.Draw(img)
    l, t, r, b = d.textbbox((0, 0), text, font=font)
    tw, th = r - l, b - t
    gw = logo_px + gap + tw
    x0 = (W - gw) // 2
    img.paste(logo, (x0, (H - logo_px) // 2), logo)
    d.text((x0 + logo_px + gap - l, (H - th) // 2 - t), text, font=font, fill=(255, 255, 255))
    return img


def to_i420(img):
    a = np.asarray(img).astype(np.float64)
    r, g, b = a[..., 0], a[..., 1], a[..., 2]
    y = 0.299 * r + 0.587 * g + 0.114 * b  # BT.601 full range, as the stock file
    u = (b - y) / 1.772 + 128
    v = (r - y) / 1.402 + 128
    sub = lambda c: c.reshape(H // 2, 2, W // 2, 2).mean(axis=(1, 3))
    out = np.zeros(YS * H + 2 * CS * (H // 2), np.uint8)
    yp = out[:YS * H].reshape(H, YS)
    up = out[YS * H:YS * H + CS * H // 2].reshape(H // 2, CS)
    vp = out[YS * H + CS * H // 2:].reshape(H // 2, CS)
    yp[:, :W] = np.clip(np.rint(y), 0, 255)
    up[:, :W // 2] = np.clip(np.rint(sub(u)), 0, 255)
    vp[:, :W // 2] = np.clip(np.rint(sub(v)), 0, 255)
    up[:, W // 2:] = 128
    vp[:, W // 2:] = 128
    return out.tobytes()


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("out")
    ap.add_argument("--png")
    ap.add_argument("--text", default="Walksnail Open")
    a = ap.parse_args()
    img = render(a.text)
    if a.png:
        img.save(a.png)
    data = to_i420(img)
    assert len(data) == 3317760
    open(a.out, "wb").write(data)
    print(f"wrote {a.out} ({len(data)} bytes)")


if __name__ == "__main__":
    main()
