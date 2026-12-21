#!/usr/bin/env python3
"""Build ModFX Pro release artwork from the real editor renders.

Inputs:  build/snaps/release/snap-t{0,1,2}-*.png (ModFXSnap, final binary)
Outputs: docs/media/banner.png (1600x600)
         docs/media/social-card.png (1200x630)
The art direction uses the plug-in's own materials: teal anodised plate,
brass rules, cream ink and amber LEDs. No third-party imagery is used.
"""
import os
import numpy as np
from PIL import Image, ImageDraw, ImageFont, ImageFilter

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SNAPS = os.path.join(ROOT, "build", "snaps", "release")
MEDIA = os.path.join(ROOT, "docs", "media")
FONTS = os.path.join(ROOT, "Assets", "Fonts")
CREAM = (244, 236, 215)
AMBER = (255, 180, 84)
TEAL = (85, 222, 196)
MUTED = (147, 188, 177)
BRASS = (190, 145, 82)

def font(name, size):
    return ImageFont.truetype(os.path.join(FONTS, name), size)

def background(w, h, seed=7):
    rng = np.random.default_rng(seed)
    yy, xx = np.mgrid[0:h, 0:w].astype(np.float32)
    y = yy / max(1, h - 1)
    x = xx / max(1, w - 1)
    top = np.array([13, 44, 46], dtype=np.float32)
    bot = np.array([4, 15, 17], dtype=np.float32)
    a = top[None, None, :] * (1 - y[..., None]) + bot[None, None, :] * y[..., None]
    a = np.broadcast_to(a, (h, w, 3)).copy()
    a += rng.normal(0, 1.05, (h, w, 1)).astype(np.float32)
    a += (rng.normal(0, 1.35, (h, 1, 1)) * np.sin(y * 90)[..., None]).astype(np.float32)
    teal_glow = np.exp(-(((x - 0.25) / 0.45) ** 2 + ((y - 0.42) / 0.65) ** 2))
    brass_glow = np.exp(-(((x - 0.86) / 0.40) ** 2 + ((y - 0.48) / 0.42) ** 2))
    a += teal_glow[..., None] * np.array([0, 15, 13], dtype=np.float32)
    a += brass_glow[..., None] * np.array([16, 9, 1], dtype=np.float32)
    vig = 1.0 - 0.23 * (((x - 0.5) * 2) ** 2 + ((y - 0.5) * 2) ** 2)
    a *= vig[..., None]
    return Image.fromarray(np.clip(a, 0, 255).astype(np.uint8), "RGB").convert("RGBA")

def shadow_text(draw, xy, text, fnt, fill, shadow=(0, 0, 0), off=5, alpha=200):
    x, y = xy
    draw.text((x + off, y + off), text, font=fnt, fill=shadow + (alpha,))
    draw.text((x, y), text, font=fnt, fill=fill)

def add_screenshot(canvas, snap_name, box):
    x, y, w, h = box
    im = Image.open(os.path.join(SNAPS, snap_name)).convert("RGB")
    im = im.resize((w, h), Image.Resampling.LANCZOS)
    shadow = Image.new("RGBA", canvas.size, (0, 0, 0, 0))
    sd = ImageDraw.Draw(shadow)
    sd.rounded_rectangle([x - 2, y + 10, x + w + 2, y + h + 18], radius=14, fill=(0, 0, 0, 230))
    shadow = shadow.filter(ImageFilter.GaussianBlur(22))
    canvas.alpha_composite(shadow)
    mask = Image.new("L", (w, h), 0)
    ImageDraw.Draw(mask).rounded_rectangle([0, 0, w - 1, h - 1], radius=12, fill=255)
    canvas.paste(im, (x, y), mask)
    d = ImageDraw.Draw(canvas)
    d.rounded_rectangle([x, y, x + w - 1, y + h - 1], radius=12, outline=BRASS, width=2)
    d.rounded_rectangle([x + 3, y + 3, x + w - 4, y + h - 4], radius=10, outline=(8, 22, 24, 150), width=1)
    # tiny amber status LED just outside the top-left bezel
    d.ellipse([x - 26, y + 16, x - 16, y + 26], fill=AMBER)
    d.ellipse([x - 26, y + 16, x - 16, y + 26], outline=(92, 52, 14, 180), width=1)

def logo(draw, x, y, size=62):
    im = Image.open(os.path.join(ROOT, "Assets", "icon-256.png")).convert("RGBA").resize((size, size), Image.Resampling.LANCZOS)
    return im

def draw_brand(canvas, x, y, icon_size, over_size):
    icon = logo(None, x, y, icon_size)
    canvas.alpha_composite(icon, (x, y))
    d = ImageDraw.Draw(canvas)
    d.text((x + icon_size + 18, y + 4), "MODDY AUDIO", font=font("IBMPlexMono-SemiBold.ttf", over_size), fill=CREAM)
    d.text((x + icon_size + 18, y + over_size + 12), "MODEL MFP-01  /  ADELAIDE", font=font("IBMPlexMono-Medium.ttf", over_size - 4), fill=MUTED)

def make_banner():
    w, h = 1600, 600
    im = background(w, h, 7)
    d = ImageDraw.Draw(im)
    # Fine circuit-like rules along the top and bottom edges
    d.line([(0, 26), (w, 26)], fill=(37, 102, 98, 190), width=1)
    d.line([(0, h - 30), (w, h - 30)], fill=(103, 78, 44, 170), width=1)
    draw_brand(im, 84, 62, 64, 19)
    title_f = font("BarlowCondensed-Bold.ttf", 140)
    tx, ty = 76, 158
    wm = d.textlength("MODFX", font=title_f)
    shadow_text(d, (tx, ty), "MODFX", title_f, CREAM, off=6, alpha=190)
    shadow_text(d, (tx + wm + 22, ty), "PRO", title_f, AMBER, off=6, alpha=190)
    tag_f = font("BarlowCondensed-SemiBold.ttf", 46)
    d.text((86, 344), "GLITCH ENGINE IN. SIX FX SLOTS OUT.", font=tag_f, fill=(205, 230, 221))
    d.line([(86, 415), (674, 415)], fill=(26, 96, 93), width=1)
    meta = font("IBMPlexMono-SemiBold.ttf", 19)
    d.text((86, 439), "VST3 + STANDALONE   /   WINDOWS x64", font=meta, fill=TEAL)
    d.text((86, 475), "18 EFFECTS   /   79 PRESETS   /   103 CONTROLS", font=meta, fill=MUTED)
    # v1.0.0 lockup at lower left, with amber LED
    pill = [86, 523, 302, 566]
    d.rounded_rectangle(pill, radius=4, fill=(12, 48, 49), outline=(45, 119, 110), width=1)
    d.ellipse([100, 539, 112, 551], fill=AMBER)
    d.text((124, 535), "RELEASE  /  v1.0.0", font=font("IBMPlexMono-SemiBold.ttf", 17), fill=CREAM)
    add_screenshot(im, "snap-t0-perform.png", (705, 54, 880, 546))
    os.makedirs(MEDIA, exist_ok=True)
    im.convert("RGB").save(os.path.join(MEDIA, "banner.png"), optimize=True)
    print("wrote docs/media/banner.png", im.size)

def make_social():
    w, h = 1200, 630
    im = background(w, h, 19)
    d = ImageDraw.Draw(im)
    d.line([(0, 24), (w, 24)], fill=(37, 102, 98, 190), width=1)
    d.line([(0, h - 26), (w, h - 26)], fill=(103, 78, 44, 170), width=1)
    draw_brand(im, 64, 52, 54, 17)
    title_f = font("BarlowCondensed-Bold.ttf", 132)
    tx, ty = 59, 138
    wm = d.textlength("MODFX", font=title_f)
    shadow_text(d, (tx, ty), "MODFX", title_f, CREAM, off=5, alpha=190)
    shadow_text(d, (tx + wm + 18, ty), "PRO", title_f, AMBER, off=5, alpha=190)
    tag_f = font("BarlowCondensed-SemiBold.ttf", 45)
    d.text((66, 298), "GLITCH ENGINE IN.", font=tag_f, fill=(205, 230, 221))
    d.text((66, 342), "SIX FX SLOTS OUT.", font=tag_f, fill=(205, 230, 221))
    meta = font("IBMPlexMono-SemiBold.ttf", 18)
    d.text((66, 430), "VST3 + STANDALONE", font=meta, fill=TEAL)
    d.text((66, 461), "WINDOWS x64  /  v1.0.0", font=meta, fill=MUTED)
    d.text((66, 519), "MODDYS.NET/MODFX", font=font("IBMPlexMono-SemiBold.ttf", 20), fill=CREAM)
    d.ellipse([66, 565, 78, 577], fill=AMBER)
    d.text((90, 560), "18 EFFECTS  /  79 PRESETS", font=meta, fill=MUTED)
    add_screenshot(im, "snap-t0-perform.png", (654, 159, 506, 314))
    im.convert("RGB").save(os.path.join(MEDIA, "social-card.png"), optimize=True)
    print("wrote docs/media/social-card.png", im.size)

if __name__ == "__main__":
    make_banner()
    make_social()
