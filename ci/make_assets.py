#!/usr/bin/env python3
"""Generate the AS5 package artwork: sce_sys/icon0.png (512x512) and sce_sys/pic1.png (1920x1080).
Everything is drawn here from plain shapes and the bundled OFL font, so the package
contains no third-party or console maker artwork."""
import math
import os
from PIL import Image, ImageDraw, ImageFont, ImageFilter

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BOLD = os.path.join(ROOT, "assets", "fonts", "Bold.ttf")
REG = os.path.join(ROOT, "assets", "fonts", "Regular.ttf")
OUT = os.path.join(ROOT, "sce_sys")


def font(path, size):
    try:
        return ImageFont.truetype(path, size)
    except Exception:
        return ImageFont.load_default()


def warm(w, h):
    """Near-black backdrop with a soft warm beam from the top-left (same idea as the in-app one)."""
    img = Image.new("RGB", (w, h))
    px = img.load()
    sx, sy, dx, dy = -0.06, -0.12, 0.8, 0.6
    for y in range(h):
        fy = y / h
        for x in range(w):
            fx = x / w
            vx, vy = (fx - sx) * (w / h), fy - sy
            dist = math.hypot(vx, vy) + 1e-4
            c = max(-1.0, min(1.0, (vx * dx + vy * dy) / dist))
            ang = math.acos(c)
            i = math.exp(-(ang / 0.3) ** 2) / (1 + dist * 1.6) * 0.85 + math.exp(-dist * dist * 9) * 0.55
            px[x, y] = (int(5 + 200 * i), int(4 + 160 * i), int(3 + 112 * i))
    return img


def bokeh(img, n, seed):
    import random
    rnd = random.Random(seed)
    layer = Image.new("RGBA", img.size, (0, 0, 0, 0))
    d = ImageDraw.Draw(layer)
    w, h = img.size
    for _ in range(n):
        r = 2 + rnd.random() * rnd.random() * w * 0.02
        x, y = rnd.random() * w, rnd.random() * h
        a = int(40 + rnd.random() * 70)
        d.ellipse((x - r, y - r, x + r, y + r), fill=(255, 214, 150, a))
    layer = layer.filter(ImageFilter.GaussianBlur(2))
    return Image.alpha_composite(img.convert("RGBA"), layer)


def wordmark(d, text, fnt, cx, cy, fill, track):
    widths = [d.textlength(ch, font=fnt) for ch in text]
    total = sum(widths) + track * (len(text) - 1)
    x = cx - total / 2
    for ch, wd in zip(text, widths):
        d.text((x, cy), ch, font=fnt, fill=fill, anchor="lm")
        x += wd + track


def make_icon(path):
    s = 512
    img = bokeh(warm(s, s), 18, 3)
    d = ImageDraw.Draw(img)
    wordmark(d, "AS5", font(BOLD, 170), s / 2, s / 2 - 10, (255, 255, 255, 255), 14)
    d.rounded_rectangle((s / 2 - 70, s / 2 + 92, s / 2 + 70, s / 2 + 98), radius=3, fill=(255, 255, 255, 170))
    img.convert("RGB").save(path, "PNG")


def make_pic1(path):
    w, h = 1920, 1080
    img = bokeh(warm(w, h), 60, 5)
    d = ImageDraw.Draw(img)
    wordmark(d, "AS5", font(BOLD, 220), w / 2, h / 2 - 40, (255, 255, 255, 255), 20)
    d.text((w / 2, h / 2 + 120), "Your games, your space", font=font(REG, 44), fill=(230, 222, 210, 255), anchor="mm")
    img.convert("RGB").save(path, "PNG")


if __name__ == "__main__":
    os.makedirs(OUT, exist_ok=True)
    make_icon(os.path.join(OUT, "icon0.png"))
    make_pic1(os.path.join(OUT, "pic1.png"))
    print("artwork written to", OUT)
