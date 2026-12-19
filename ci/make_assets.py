#!/usr/bin/env python3
"""Generate the package artwork: sce_sys/icon0.png (512x512) and sce_sys/pic1.png (1920x1080).
Everything is drawn here from plain shapes and the bundled OFL font, so the package
contains no third-party or Sony artwork."""
import os
from PIL import Image, ImageDraw, ImageFont, ImageOps

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BOLD = os.path.join(ROOT, "assets", "fonts", "Bold.ttf")
REG = os.path.join(ROOT, "assets", "fonts", "Regular.ttf")
OUT = os.path.join(ROOT, "sce_sys")


def font(path, size):
    try:
        return ImageFont.truetype(path, size)
    except Exception:
        return ImageFont.load_default()


def backdrop(w, h, glow, base, centre, spread):
    img = Image.new("RGB", (w, h), base)
    size = int(max(w, h) * spread)
    mask = ImageOps.invert(Image.radial_gradient("L")).resize((size, size), Image.BICUBIC)
    full = Image.new("L", (w, h), 0)
    full.paste(mask, (int(centre[0] * w) - size // 2, int(centre[1] * h) - size // 2))
    img.paste(Image.new("RGB", (w, h), glow), (0, 0), full)
    return img


def centred(draw, text, fnt, y, width, fill):
    tw = draw.textlength(text, font=fnt)
    draw.text(((width - tw) / 2, y), text, font=fnt, fill=fill)


def make_icon(path):
    s = 512
    img = backdrop(s, s, (48, 92, 214), (5, 9, 24), (0.5, 0.28), 1.7).convert("RGBA")
    layer = Image.new("RGBA", (s, s), (0, 0, 0, 0))
    d = ImageDraw.Draw(layer)
    d.rounded_rectangle((26, 150, 146, 270), radius=26, fill=(255, 255, 255, 60))
    d.rounded_rectangle((366, 150, 486, 270), radius=26, fill=(255, 255, 255, 60))
    d.rounded_rectangle((176, 116, 336, 276), radius=34, fill=(245, 248, 255, 255))
    d.rounded_rectangle((164, 104, 348, 288), radius=42, outline=(255, 255, 255, 255), width=6)
    d.polygon([(234, 158), (234, 234), (296, 196)], fill=(22, 46, 120, 255))
    centred(d, "NEXT-GEN", font(BOLD, 66), 318, s, (255, 255, 255, 255))
    centred(d, "LAUNCHER", font(REG, 36), 404, s, (176, 198, 240, 255))
    Image.alpha_composite(img, layer).convert("RGB").save(path, "PNG")


def make_pic1(path):
    w, h = 1920, 1080
    img = backdrop(w, h, (34, 70, 170), (3, 6, 16), (0.78, 0.05), 1.3).convert("RGBA")
    layer = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    d = ImageDraw.Draw(layer)
    x = 96
    for i in range(9):
        size = 200 if i == 0 else 132
        r = int(size * 0.14)
        d.rounded_rectangle((x, 136, x + size, 136 + size), radius=r, fill=(255, 255, 255, 235 if i == 0 else 46))
        if i == 0:
            d.rounded_rectangle((x - 8, 128, x + size + 8, 136 + size + 8), radius=r + 8, outline=(255, 255, 255, 255), width=4)
        x += size + 22
    d.text((96, 420), "Next-Gen Launcher", font=font(BOLD, 96), fill=(255, 255, 255, 255))
    d.text((100, 548), "A PS5-style home screen for your PS4", font=font(REG, 40), fill=(184, 196, 218, 255))
    Image.alpha_composite(img, layer).convert("RGB").save(path, "PNG")


if __name__ == "__main__":
    os.makedirs(OUT, exist_ok=True)
    make_icon(os.path.join(OUT, "icon0.png"))
    make_pic1(os.path.join(OUT, "pic1.png"))
    print("artwork written to", OUT)
