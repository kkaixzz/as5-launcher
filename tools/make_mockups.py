#!/usr/bin/env python3
"""
AS5 concept mockups.

Draws original concept mockups of the AS5 screens with Pillow and numpy:
boot, account select, home, Control Center and Settings. These are design
mockups, not captures from a PS4. Game names and artwork in them are made up
and drawn from simple shapes; the real AS5 only shows titles installed on the
console. Output: docs/screenshots/*.png (1920x1080).

Usage: python3 tools/make_mockups.py   (needs Pillow, numpy and the Poppins font,
       found in assets/fonts or the system font folders)
"""
import math
import os
import random

import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont

W, H = 1920, 1080
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, "docs", "screenshots")
BLUE = (47, 140, 255)
BLUE2 = (77, 163, 255)
WHITE = (255, 255, 255)
MUTED = (150, 158, 172)
GOLD = (255, 196, 120)

FONT_DIRS = [os.path.join(ROOT, "assets", "fonts"), "/usr/share/fonts/truetype/google-fonts",
             "/usr/share/fonts/truetype/poppins", "/usr/share/fonts/truetype/dejavu"]


def font(size, weight="Regular"):
    for d in FONT_DIRS:
        for name in ("Poppins-%s.ttf" % weight, "%s.ttf" % weight):
            p = os.path.join(d, name)
            if os.path.exists(p):
                return ImageFont.truetype(p, size)
    return ImageFont.truetype("DejaVuSans.ttf", size)


# ------------------------------------------------------------ backgrounds
def warm_backdrop(seed=5):
    """Near black with a soft warm beam from the top left and drifting dust."""
    y, x = np.mgrid[0:H, 0:W].astype(np.float32)
    img = np.zeros((H, W, 3), np.float32)
    img[:] = (6, 6, 8)
    # beam: brightness falls off with distance from a diagonal line and from the corner
    ang = math.radians(35)
    dx, dy = math.cos(ang), math.sin(ang)
    px, py = x + 120, y + 160
    along = px * dx + py * dy
    across = np.abs(-px * dy + py * dx)
    spread = 120 + along * 0.38
    beam = np.exp(-(across / spread) ** 2) * np.exp(-along / 1100.0)
    for i, c in enumerate((255, 190, 120)):
        img[..., i] += beam * c * 0.55
    glow = np.exp(-((x + 60) ** 2 + (y + 60) ** 2) / (2 * 260.0 ** 2))
    for i, c in enumerate((255, 210, 150)):
        img[..., i] += glow * c * 0.35
    base = Image.fromarray(np.clip(img, 0, 255).astype(np.uint8))
    # bokeh dust
    rnd = random.Random(seed)
    dust = Image.new("RGB", (W, H))
    dd = ImageDraw.Draw(dust)
    for _ in range(170):
        cx, cy = rnd.uniform(0, W), rnd.uniform(0, H)
        r = rnd.choice([1.5, 2, 2.5, 3, 4, 6, 9])
        b = rnd.uniform(0.15, 0.8) * (1.0 if r < 5 else 0.45)
        col = tuple(int(c * b) for c in GOLD)
        dd.ellipse((cx - r, cy - r, cx + r, cy + r), fill=col)
    dust = dust.filter(ImageFilter.GaussianBlur(1.6))
    return Image.fromarray(np.clip(np.asarray(base, np.int32) + np.asarray(dust, np.int32), 0, 255).astype(np.uint8))


def scene_art(w, h, seed, hue):
    """Made-up 'game art': layered mountains, a sky gradient and a moon."""
    rnd = random.Random(seed)
    y = np.linspace(0, 1, h)[:, None]
    top = np.array(hue[0], np.float32)
    bot = np.array(hue[1], np.float32)
    sky = (top * (1 - y)[..., None] + bot * y[..., None]) * np.ones((1, w, 1), np.float32)
    img = Image.fromarray(np.clip(sky, 0, 255).astype(np.uint8))
    d = ImageDraw.Draw(img)
    mx, my, mr = rnd.uniform(0.55, 0.85) * w, rnd.uniform(0.12, 0.3) * h, rnd.uniform(0.06, 0.16) * w
    d.ellipse((mx - mr, my - mr, mx + mr, my + mr), fill=tuple(min(255, int(c * 1.6 + 40)) for c in hue[1]))
    for layer in range(4):
        base_y = h * (0.5 + layer * 0.12)
        k = 0.35 + layer * 0.17
        col = tuple(int(c * (0.55 - layer * 0.12)) for c in hue[1])
        pts = [(0, h)]
        xx = 0.0
        while xx <= w + 40:
            pts.append((xx, base_y - rnd.uniform(0.02, 0.22) * h * (1 - layer * 0.2)))
            xx += rnd.uniform(0.05, 0.14) * w
        pts.append((w, h))
        d.polygon(pts, fill=col)
        _ = k
    return img.filter(ImageFilter.GaussianBlur(0.8))


# ------------------------------------------------------------ primitives
def rgba(c, a):
    return (c[0], c[1], c[2], int(a))


def glass(img, box, radius=26, alpha=150, blur=18, outline=50):
    x0, y0, x1, y1 = [int(v) for v in box]
    region = img.crop((x0, y0, x1, y1)).filter(ImageFilter.GaussianBlur(blur))
    tint = Image.new("RGB", region.size, (14, 16, 22))
    region = Image.blend(region, tint, alpha / 255.0)
    mask = Image.new("L", region.size, 0)
    ImageDraw.Draw(mask).rounded_rectangle((0, 0, x1 - x0 - 1, y1 - y0 - 1), radius, fill=255)
    img.paste(region, (x0, y0), mask)
    ov = Image.new("RGBA", img.size, (0, 0, 0, 0))
    ImageDraw.Draw(ov).rounded_rectangle(box, radius, outline=(255, 255, 255, outline), width=2)
    img.paste(Image.alpha_composite(img.convert("RGBA"), ov).convert("RGB"))


def overlay(img, fn):
    ov = Image.new("RGBA", img.size, (0, 0, 0, 0))
    fn(ImageDraw.Draw(ov))
    img.paste(Image.alpha_composite(img.convert("RGBA"), ov).convert("RGB"))


def glow(img, fn, radius=14, strength=1.0):
    layer = Image.new("RGB", img.size, (0, 0, 0))
    fn(ImageDraw.Draw(layer))
    g = layer.filter(ImageFilter.GaussianBlur(radius))
    arr = np.asarray(img, np.float32) + np.asarray(g, np.float32) * strength
    img.paste(Image.fromarray(np.clip(arr, 0, 255).astype(np.uint8)))


def text(d, xy, s, size, fill=WHITE, weight="Regular", anchor="la"):
    d.text(xy, s, font=font(size, weight), fill=fill, anchor=anchor)


def circle_paste(img, art, cx, cy, r):
    art = art.resize((2 * r, 2 * r), Image.LANCZOS)
    m = Image.new("L", (2 * r * 4, 2 * r * 4), 0)
    ImageDraw.Draw(m).ellipse((0, 0, 8 * r - 1, 8 * r - 1), fill=255)
    m = m.resize((2 * r, 2 * r), Image.LANCZOS)
    img.paste(art, (cx - r, cy - r), m)


def round_paste(img, art, box, radius):
    x0, y0, x1, y1 = [int(v) for v in box]
    art = art.resize((x1 - x0, y1 - y0), Image.LANCZOS)
    m = Image.new("L", art.size, 0)
    ImageDraw.Draw(m).rounded_rectangle((0, 0, art.size[0] - 1, art.size[1] - 1), radius, fill=255)
    img.paste(art, (x0, y0), m)


def avatar(seed, hue):
    """Original generated avatar: soft gradient disc with an abstract figure."""
    a = scene_art(256, 256, seed, hue)
    d = ImageDraw.Draw(a)
    shade = tuple(int(c * 0.25) for c in hue[1])
    d.ellipse((88, 54, 168, 134), fill=shade)
    d.ellipse((48, 146, 208, 320), fill=shade)
    return a


def as5_logo(img, cx, cy, h, alpha=255):
    """Minimal AS5 wordmark: open 'A' chevron (no bar), then S and 5."""
    f = font(int(h * 1.25), "Light") if os.path.exists("/usr/share/fonts/truetype/google-fonts/Poppins-Light.ttf") else font(int(h * 1.25))
    gap = h * 0.42
    s_w = f.getlength("S")
    five_w = f.getlength("5")
    a_w = h * 0.95
    total = a_w + gap + s_w + gap * 0.8 + five_w
    x = cx - total / 2

    def draw(d, col):
        lw = max(3, int(h * 0.075))
        d.line([(x, cy + h / 2), (x + a_w / 2, cy - h / 2), (x + a_w, cy + h / 2)], fill=col, width=lw, joint="curve")
        d.text((x + a_w + gap, cy), "S", font=f, fill=col, anchor="lm")
        d.text((x + a_w + gap + s_w + gap * 0.8, cy), "5", font=f, fill=col, anchor="lm")
    glow(img, lambda d: draw(d, (90, 150, 255)), radius=int(h * 0.35), strength=0.45 * alpha / 255)
    overlay(img, lambda d: draw(d, (255, 255, 255, alpha)))


# ------------------------------------------------------------ icons (line style)
def icon(d, kind, cx, cy, s, col=(255, 255, 255, 235), w=3):
    r = s / 2
    if kind == "home":
        d.line([(cx - r, cy), (cx, cy - r), (cx + r, cy)], fill=col, width=w)
        d.rectangle((cx - r * 0.65, cy, cx + r * 0.65, cy + r * 0.85), outline=col, width=w)
    elif kind == "bell":
        d.arc((cx - r * 0.7, cy - r * 0.9, cx + r * 0.7, cy + r * 0.5), 180, 360, fill=col, width=w)
        d.line([(cx - r * 0.7, cy - r * 0.2), (cx - r * 0.7, cy + r * 0.45)], fill=col, width=w)
        d.line([(cx + r * 0.7, cy - r * 0.2), (cx + r * 0.7, cy + r * 0.45)], fill=col, width=w)
        d.line([(cx - r * 0.9, cy + r * 0.5), (cx + r * 0.9, cy + r * 0.5)], fill=col, width=w)
        d.ellipse((cx - r * 0.15, cy + r * 0.65, cx + r * 0.15, cy + r * 0.95), outline=col, width=w)
    elif kind == "friends":
        d.ellipse((cx - r * 0.75, cy - r * 0.8, cx - r * 0.05, cy - r * 0.1), outline=col, width=w)
        d.arc((cx - r * 1.0, cy - r * 0.05, cx + r * 0.2, cy + r * 1.2), 180, 360, fill=col, width=w)
        d.ellipse((cx + r * 0.1, cy - r * 0.65, cx + r * 0.7, cy - r * 0.05), outline=col, width=w)
        d.arc((cx - r * 0.05, cy + r * 0.05, cx + r * 1.0, cy + r * 1.1), 200, 360, fill=col, width=w)
    elif kind == "music":
        d.line([(cx - r * 0.3, cy + r * 0.6), (cx - r * 0.3, cy - r * 0.8), (cx + r * 0.7, cy - r)], fill=col, width=w)
        d.line([(cx + r * 0.7, cy - r), (cx + r * 0.7, cy + r * 0.4)], fill=col, width=w)
        d.ellipse((cx - r * 0.8, cy + r * 0.35, cx - r * 0.25, cy + r * 0.85), outline=col, width=w)
        d.ellipse((cx + r * 0.2, cy + r * 0.15, cx + r * 0.75, cy + r * 0.65), outline=col, width=w)
    elif kind == "sound":
        d.polygon([(cx - r * 0.9, cy - r * 0.3), (cx - r * 0.45, cy - r * 0.3), (cx, cy - r * 0.8),
                   (cx, cy + r * 0.8), (cx - r * 0.45, cy + r * 0.3), (cx - r * 0.9, cy + r * 0.3)], outline=col)
        d.line([(cx - r * 0.9, cy - r * 0.3), (cx - r * 0.45, cy - r * 0.3), (cx, cy - r * 0.8), (cx, cy + r * 0.8),
                (cx - r * 0.45, cy + r * 0.3), (cx - r * 0.9, cy + r * 0.3), (cx - r * 0.9, cy - r * 0.3)], fill=col, width=w)
        d.arc((cx - r * 0.3, cy - r * 0.5, cx + r * 0.5, cy + r * 0.5), 300, 60, fill=col, width=w)
        d.arc((cx - r * 0.3, cy - r * 0.9, cx + r * 0.95, cy + r * 0.9), 300, 60, fill=col, width=w)
    elif kind == "mic":
        d.rounded_rectangle((cx - r * 0.3, cy - r, cx + r * 0.3, cy + r * 0.25), r * 0.3, outline=col, width=w)
        d.arc((cx - r * 0.65, cy - r * 0.6, cx + r * 0.65, cy + r * 0.6), 0, 180, fill=col, width=w)
        d.line([(cx, cy + r * 0.6), (cx, cy + r)], fill=col, width=w)
    elif kind == "pad":
        d.rounded_rectangle((cx - r, cy - r * 0.55, cx + r, cy + r * 0.6), r * 0.45, outline=col, width=w)
        d.line([(cx - r * 0.6, cy), (cx - r * 0.2, cy)], fill=col, width=w)
        d.line([(cx - r * 0.4, cy - r * 0.2), (cx - r * 0.4, cy + r * 0.2)], fill=col, width=w)
        d.ellipse((cx + r * 0.3, cy - r * 0.2, cx + r * 0.42, cy - r * 0.08), fill=col)
        d.ellipse((cx + r * 0.5, cy + r * 0.02, cx + r * 0.62, cy + r * 0.14), fill=col)
    elif kind == "power":
        d.arc((cx - r * 0.8, cy - r * 0.8, cx + r * 0.8, cy + r * 0.8), 300, 240, fill=col, width=w)
        d.line([(cx, cy - r), (cx, cy - r * 0.05)], fill=col, width=w)
    elif kind == "switch":
        d.rounded_rectangle((cx - r, cy - r * 0.7, cx + r * 0.3, cy + r * 0.4), 6, outline=col, width=w)
        d.rounded_rectangle((cx - r * 0.5, cy - r * 0.3, cx + r, cy + r * 0.8), 6, outline=col, width=w)
    elif kind == "search":
        d.ellipse((cx - r * 0.8, cy - r * 0.8, cx + r * 0.4, cy + r * 0.4), outline=col, width=w)
        d.line([(cx + r * 0.3, cy + r * 0.3), (cx + r * 0.9, cy + r * 0.9)], fill=col, width=w + 1)
    elif kind == "gear":
        for k in range(8):
            a = k * math.pi / 4
            d.line([(cx + math.cos(a) * r * 0.55, cy + math.sin(a) * r * 0.55),
                    (cx + math.cos(a) * r * 0.95, cy + math.sin(a) * r * 0.95)], fill=col, width=w + 2)
        d.ellipse((cx - r * 0.65, cy - r * 0.65, cx + r * 0.65, cy + r * 0.65), outline=col, width=w)
        d.ellipse((cx - r * 0.25, cy - r * 0.25, cx + r * 0.25, cy + r * 0.25), outline=col, width=w)
    elif kind == "grid":
        q = r * 0.42
        for ox in (-1, 1):
            for oy in (-1, 1):
                d.rounded_rectangle((cx + ox * r * 0.5 - q, cy + oy * r * 0.5 - q, cx + ox * r * 0.5 + q, cy + oy * r * 0.5 + q), 5, outline=col, width=w)
    elif kind == "plus":
        d.line([(cx - r * 0.6, cy), (cx + r * 0.6, cy)], fill=col, width=w)
        d.line([(cx, cy - r * 0.6), (cx, cy + r * 0.6)], fill=col, width=w)
    elif kind == "user":
        d.ellipse((cx - r * 0.4, cy - r * 0.9, cx + r * 0.4, cy - r * 0.1), outline=col, width=w)
        d.arc((cx - r * 0.85, cy, cx + r * 0.85, cy + r * 1.5), 180, 360, fill=col, width=w)
    elif kind == "system":
        d.rounded_rectangle((cx - r, cy - r * 0.7, cx + r, cy + r * 0.5), 6, outline=col, width=w)
        d.line([(cx - r * 0.4, cy + r * 0.85), (cx + r * 0.4, cy + r * 0.85)], fill=col, width=w)
    elif kind == "palette":
        d.ellipse((cx - r, cy - r, cx + r, cy + r), outline=col, width=w)
        for a in (200, 250, 300, 350):
            t = math.radians(a)
            d.ellipse((cx + math.cos(t) * r * 0.55 - 4, cy + math.sin(t) * r * 0.55 - 4,
                       cx + math.cos(t) * r * 0.55 + 4, cy + math.sin(t) * r * 0.55 + 4), fill=col)
    elif kind == "display":
        d.rounded_rectangle((cx - r, cy - r * 0.7, cx + r, cy + r * 0.45), 5, outline=col, width=w)
        d.line([(cx, cy + r * 0.45), (cx, cy + r * 0.8)], fill=col, width=w)
        d.line([(cx - r * 0.45, cy + r * 0.85), (cx + r * 0.45, cy + r * 0.85)], fill=col, width=w)
    elif kind == "storage":
        for k in range(3):
            yy = cy - r * 0.8 + k * r * 0.6
            d.rounded_rectangle((cx - r, yy, cx + r, yy + r * 0.45), 5, outline=col, width=w)
    elif kind == "network":
        for k, rr in enumerate((1.0, 0.65, 0.3)):
            d.arc((cx - r * rr, cy - r * rr + r * 0.4, cx + r * rr, cy + r * rr + r * 0.4), 225, 315, fill=col, width=w)
        d.ellipse((cx - 4, cy + r * 0.35, cx + 4, cy + r * 0.35 + 8), fill=col)
    elif kind == "info":
        d.ellipse((cx - r, cy - r, cx + r, cy + r), outline=col, width=w)
        d.line([(cx, cy - r * 0.1), (cx, cy + r * 0.5)], fill=col, width=w)
        d.ellipse((cx - 3, cy - r * 0.5, cx + 3, cy - r * 0.5 + 6), fill=col)


def clock(d, x, y, size=34):
    text(d, (x, y), "5:33 PM", size, anchor="ra")


def hint(d, x, y, label, key):
    """Neutral button hint: a rounded key label (A / B / Menu), no console symbols."""
    f = font(22, "Medium")
    kw = f.getlength(key) + 22
    tw = font(26).getlength(label)
    x0 = x - tw - kw - 14
    d.rounded_rectangle((x0, y - 17, x0 + kw, y + 17), 9, outline=(255, 255, 255, 200), width=2)
    d.text((x0 + kw / 2, y), key, font=f, fill=(255, 255, 255, 230), anchor="mm")
    d.text((x, y), label, font=font(26), fill=(255, 255, 255, 230), anchor="rm")


def concept_tag(img):
    overlay(img, lambda d: d.text((40, H - 34), "AS5 concept mockup, not a capture from a console", font=font(20), fill=(255, 255, 255, 90), anchor="lm"))


# ------------------------------------------------------------ screens
HUES = [((10, 24, 60), (40, 90, 160)), ((60, 20, 30), (200, 90, 60)), ((14, 40, 40), (60, 160, 150)),
        ((30, 14, 60), (130, 70, 200)), ((8, 12, 30), (60, 70, 130)), ((20, 40, 70), (120, 170, 210)),
        ((50, 10, 20), (190, 40, 60)), ((10, 40, 30), (70, 150, 110))]
TITLES = ["Nebula Drift", "Emberfall", "Tidebound", "Lumen Reign", "Void Harvest", "Aster Crest", "Redline", "Verdant"]


def boot():
    img = warm_backdrop(3)
    as5_logo(img, W // 2, H // 2, 120)
    glow(img, lambda d: d.ellipse((W / 2 - 260, H / 2 + 95, W / 2 + 260, H / 2 + 105), fill=(255, 190, 110)), radius=10, strength=1.2)
    concept_tag(img)
    return img


def accounts():
    img = warm_backdrop(11)
    d = ImageDraw.Draw(img, "RGBA")
    text(d, (W // 2, 150), "Welcome back to AS5", 64, weight="Light", anchor="mm")
    text(d, (W // 2, 225), "Who's playing this AS5?", 32, fill=(220, 220, 225), anchor="mm")
    clock(d, W - 80, 60)
    cy = 520
    xs = [560, 810, 1110, 1370]
    # add user
    d.ellipse((xs[0] - 75, cy - 75, xs[0] + 75, cy + 75), fill=(255, 255, 255, 30), outline=(255, 255, 255, 90), width=2)
    icon(d, "plus", xs[0], cy, 70)
    text(d, (xs[0], cy + 120), "Add User", 28, anchor="mm")
    # focused profile
    fx = xs[1] + 40
    glow(img, lambda g: g.ellipse((fx - 128, cy - 128, fx + 128, cy + 128), outline=BLUE2, width=8), radius=16, strength=0.9)
    circle_paste(img, avatar(4, HUES[0]), fx, cy, 118)
    d = ImageDraw.Draw(img, "RGBA")
    d.ellipse((fx - 126, cy - 126, fx + 126, cy + 126), outline=(255, 255, 255, 255), width=5)
    icon(d, "pad", fx - 14, cy - 175, 34, w=2)
    text(d, (fx + 16, cy - 175), "1", 26, weight="Medium", anchor="lm")
    text(d, (fx, cy + 165), "Zen", 40, weight="Medium", anchor="mm")
    text(d, (fx, cy + 212), "Menu  Options", 22, fill=MUTED, anchor="mm")
    # other profiles
    circle_paste(img, avatar(9, HUES[1]), xs[2] + 60, cy, 80)
    d = ImageDraw.Draw(img, "RGBA")
    text(d, (xs[2] + 60, cy + 120), "Mira", 28, fill=(220, 220, 225), anchor="mm")
    d.ellipse((xs[3] + 60 - 80, cy - 80, xs[3] + 60 + 80, cy + 80), fill=(255, 255, 255, 22), outline=(255, 255, 255, 70), width=2)
    icon(d, "user", xs[3] + 60, cy, 70)
    text(d, (xs[3] + 60, cy + 120), "Guest", 28, fill=(220, 220, 225), anchor="mm")
    # power
    d.ellipse((W / 2 - 42, 880, W / 2 + 42, 964), outline=(255, 255, 255, 150), width=2)
    icon(d, "power", W / 2, 922, 40)
    hint(d, W - 80, H - 70, "Select", "A")
    concept_tag(img)
    return img


def home():
    art = scene_art(W, H, 21, HUES[0])
    a = np.asarray(art, np.float32)
    yy = np.linspace(0, 1, H)[:, None, None]
    a = a * (0.55 + 0.45 * (1 - yy)) * 0.9
    a[:, :, :] *= np.linspace(1.0, 0.75, W)[None, :, None]
    img = Image.fromarray(np.clip(a, 0, 255).astype(np.uint8))
    d = ImageDraw.Draw(img, "RGBA")
    text(d, (110, 70), "Games", 38, weight="Medium")
    d.rounded_rectangle((110, 124, 228, 128), 2, fill=BLUE2 + (255,))
    text(d, (280, 70), "Media", 38, fill=(255, 255, 255, 120))
    icon(d, "search", 1380, 96, 36)
    icon(d, "gear", 1470, 96, 38)
    circle_paste(img, avatar(4, HUES[0]), 1565, 96, 30)
    d = ImageDraw.Draw(img, "RGBA")
    d.ellipse((1584, 112, 1600, 128), fill=(61, 220, 132, 255), outline=(0, 0, 0, 255), width=2)
    d.line([(1640, 76), (1640, 116)], fill=(255, 255, 255, 80), width=2)
    clock(d, W - 90, 76)
    # tiles
    x, y0 = 110, 170
    for i in range(8):
        big = i == 0
        s = 250 if big else 170
        y = y0 if big else y0 + 40
        if big:
            glow(img, lambda g: g.rounded_rectangle((x - 6, y - 6, x + s + 6, y + s + 6), 30, outline=BLUE2, width=6), radius=14, strength=0.8)
        round_paste(img, scene_art(s, s, 21 + i, HUES[i]), (x, y, x + s, y + s), 24 if big else 20)
        d = ImageDraw.Draw(img, "RGBA")
        if big:
            d.rounded_rectangle((x - 4, y - 4, x + s + 4, y + s + 4), 28, outline=(255, 255, 255, 255), width=4)
            text(d, (x, y + s + 22), TITLES[i], 34, weight="Medium")
        x += s + 26
    d.rounded_rectangle((x, y0 + 40, x + 170, y0 + 210), 20, fill=(255, 255, 255, 26), outline=(255, 255, 255, 60), width=2)
    icon(d, "grid", x + 85, y0 + 125, 56)
    # hero buttons
    d.rounded_rectangle((110, 560, 330, 630), 35, fill=(255, 255, 255, 240))
    text(d, (220, 595), "Play", 30, fill=(0, 0, 0), weight="Medium", anchor="mm")
    d.ellipse((350, 560, 420, 630), fill=(255, 255, 255, 40), outline=(255, 255, 255, 90), width=2)
    for k in (-14, 0, 14):
        d.ellipse((385 + k - 4, 591, 385 + k + 4, 599), fill=(255, 255, 255, 230))
    text(d, (110, 650), "Last played 2 hours ago  |  12 h 40 min played", 24, fill=(220, 225, 235))
    # cards
    cards = [(110, 440), (580, 360), (970, 420), (1420, 390)]
    for cx, cw in cards:
        glass(img, (cx, 760, cx + cw, 920), radius=26, alpha=170)
    d = ImageDraw.Draw(img, "RGBA")
    d.ellipse((150, 790, 250, 890), outline=(255, 255, 255, 40), width=8)
    d.arc((150, 790, 250, 890), -90, -90 + 360 * 0.38, fill=BLUE2 + (255,), width=8)
    text(d, (200, 840), "38%", 26, weight="Medium", anchor="mm")
    text(d, (290, 812), "Continue Playing", 22, fill=MUTED)
    text(d, (290, 846), "Nebula Drift", 30, weight="Medium")
    text(d, (620, 800), "Playtime this week", 22, fill=MUTED)
    text(d, (620, 836), "6 h 15 min", 40, weight="Medium")
    text(d, (1010, 800), "Console Storage", 24, weight="Medium")
    d.rounded_rectangle((1010, 850, 1350, 862), 6, fill=(255, 255, 255, 40))
    d.rounded_rectangle((1010, 850, 1010 + 340 * 0.58, 862), 6, fill=BLUE2 + (255,))
    text(d, (1010, 875), "412 GB free of 1 TB", 22, fill=MUTED)
    d.ellipse((1455, 795, 1545, 885), outline=(61, 220, 132, 220), width=3)
    icon(d, "pad", 1500, 840, 46)
    text(d, (1570, 812), "Controller 1", 28, weight="Medium")
    text(d, (1570, 850), "Battery 70%", 22, fill=MUTED)
    hint(d, W - 90, H - 70, "Play", "A")
    concept_tag(img)
    return img


def control_center():
    base = home()
    a = np.asarray(base, np.float32) * 0.45
    img = Image.fromarray(a.astype(np.uint8)).filter(ImageFilter.GaussianBlur(6))
    # cards row
    cw, ch, gap = 420, 220, 30
    x0 = (W - (cw * 3 + gap * 2)) // 2
    for i in range(3):
        glass(img, (x0 + i * (cw + gap), 560, x0 + i * (cw + gap) + cw, 560 + ch), alpha=190)
    d = ImageDraw.Draw(img, "RGBA")
    cx = x0 + 34
    text(d, (cx, 590), "Now Playing", 22, fill=MUTED)
    text(d, (cx, 625), "Ambient 1  |  AS5 Music", 30, weight="Medium")
    d.rounded_rectangle((cx, 700, cx + 350, 708), 4, fill=(255, 255, 255, 50))
    d.rounded_rectangle((cx, 700, cx + 140, 708), 4, fill=BLUE2 + (255,))
    cx = x0 + cw + gap + 34
    text(d, (cx, 590), "Notifications", 22, fill=MUTED)
    text(d, (cx, 625), "Game list updated", 30, weight="Medium")
    text(d, (cx, 670), "24 titles found on this console", 22, fill=(210, 215, 225))
    cx = x0 + 2 * (cw + gap) + 34
    text(d, (cx, 590), "Friends (local)", 22, fill=MUTED)
    for k, nm in enumerate(["Mira", "Jon", "Ana"]):
        circle_paste(img, avatar(30 + k, HUES[k + 2]), cx + 32 + k * 120, 670, 32)
        d = ImageDraw.Draw(img, "RGBA")
        text(d, (cx + 32 + k * 120, 722), nm, 20, fill=(220, 220, 225), anchor="mm")
    # bottom bar
    glass(img, (0, 820, W, H), radius=0, alpha=215, blur=24, outline=0)
    d = ImageDraw.Draw(img, "RGBA")
    d.line([(0, 820), (W, 820)], fill=(255, 255, 255, 40), width=2)
    names = ["home", "switch", "bell", "friends", "music", "sound", "mic", "pad"]
    labels = ["Home", "Switcher", "Notifications", "Friends", "Music", "Sound", "Mic", "Controller"]
    xs = [200 + i * 150 for i in range(8)]
    focus = 4
    for i, k in enumerate(names):
        if i == focus:
            d.ellipse((xs[i] - 48, 902 - 48, xs[i] + 48, 902 + 48), fill=(255, 255, 255, 255))
            icon(d, k, xs[i], 902, 42, col=(0, 0, 0, 255))
            text(d, (xs[i], 830), labels[i], 26, weight="Medium", anchor="mt")
        else:
            icon(d, k, xs[i], 902, 40)
    d.ellipse((W - 200 - 48, 902 - 48, W - 200 + 48, 902 + 48), outline=(255, 255, 255, 90), width=2)
    icon(d, "power", W - 200, 902, 40)
    concept_tag(img)
    return img


def settings():
    img = Image.new("RGB", (W, H), (0, 0, 0))
    glow(img, lambda d: d.ellipse((-300, -300, 700, 500), fill=(20, 50, 110)), radius=160, strength=0.8)
    d = ImageDraw.Draw(img, "RGBA")
    icon(d, "gear", 130, 96, 44)
    text(d, (180, 96), "Settings", 46, weight="Medium", anchor="lm")
    clock(d, W - 90, 76)
    cats = [("system", "System"), ("user", "Accounts"), ("palette", "Appearance"), ("display", "Display"),
            ("sound", "Sound"), ("pad", "Controllers"), ("storage", "Storage"), ("network", "Network"),
            ("bell", "Notifications"), ("info", "About AS5")]
    for i, (k, nm) in enumerate(cats):
        y = 190 + i * 78
        if i == 4:
            d.rounded_rectangle((100, y - 32, 560, y + 32), 18, fill=(255, 255, 255, 34), outline=BLUE2 + (255,), width=2)
        icon(d, k, 150, y, 30, w=2)
        text(d, (195, y), nm, 30, fill=(255, 255, 255, 255 if i == 4 else 170), weight="Medium" if i == 4 else "Regular", anchor="lm")
    glass(img, (640, 160, 1820, 960), radius=30, alpha=200)
    d = ImageDraw.Draw(img, "RGBA")
    text(d, (700, 205), "Sound", 40, weight="Medium")
    rows = [("Master volume", 80), ("Interface sounds", 70), ("Background music", 45)]
    for i, (nm, v) in enumerate(rows):
        y = 320 + i * 110
        if i == 1:
            d.rounded_rectangle((680, y - 46, 1780, y + 46), 18, fill=(255, 255, 255, 22), outline=(255, 255, 255, 200), width=2)
        text(d, (720, y), nm, 30, anchor="lm")
        d.rounded_rectangle((1240, y - 5, 1640, y + 5), 5, fill=(255, 255, 255, 45))
        d.rounded_rectangle((1240, y - 5, 1240 + 4 * v, y + 5), 5, fill=BLUE2 + (255,))
        d.ellipse((1240 + 4 * v - 14, y - 14, 1240 + 4 * v + 14, y + 14), fill=(255, 255, 255, 255))
        text(d, (1740, y), str(v), 28, fill=(210, 215, 225), anchor="rm")
    toggles = [("Mute all", False), ("Startup sound", True), ("Music ducking for menus", True)]
    for i, (nm, on) in enumerate(toggles):
        y = 650 + i * 100
        text(d, (720, y), nm, 30, anchor="lm")
        d.rounded_rectangle((1660, y - 20, 1740, y + 20), 20, fill=(BLUE + (255,)) if on else (255, 255, 255, 50))
        kx = 1720 if on else 1680
        d.ellipse((kx - 16, y - 16, kx + 16, y + 16), fill=(255, 255, 255, 255))
    hint(d, W - 260, H - 70, "Back", "B")
    hint(d, W - 90, H - 70, "Change", "A")
    concept_tag(img)
    return img


def main():
    os.makedirs(OUT, exist_ok=True)
    for name, fn in [("boot", boot), ("account-select", accounts), ("home", home),
                     ("control-center", control_center), ("settings", settings)]:
        p = os.path.join(OUT, name + ".png")
        fn().save(p, optimize=True)
        print("wrote", os.path.relpath(p, ROOT), os.path.getsize(p) // 1024, "KB")


if __name__ == "__main__":
    main()
