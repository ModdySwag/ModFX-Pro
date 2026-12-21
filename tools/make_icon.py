#!/usr/bin/env python3
"""Generate the ModFX Pro application icon (Assets/icon.ico) procedurally.

The mark is a dark-teal anodised rounded plate carrying a brass knob with an
ivory pointer and an amber LED - the same vocabulary as the editor's faceplate.
Rendered at 256 px and resampled to every ICO size; the small sizes get a
simplified pass (thicker pointer) so the mark still reads at 16 px.
"""
import math
import os

from PIL import Image, ImageDraw, ImageFilter

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, "Assets", "icon.ico")

S = 256


def lerp(a, b, t):
    return tuple(int(round(a[i] + (b[i] - a[i]) * t)) for i in range(len(a)))


def radial(size, inner, outer, cx=0.5, cy=0.5, r=0.5):
    img = Image.new("RGB", (size, size))
    px = img.load()
    for y in range(size):
        for x in range(size):
            d = math.hypot((x + 0.5) / size - cx, (y + 0.5) / size - cy) / r
            px[x, y] = lerp(inner, outer, max(0.0, min(1.0, d)))
    return img


def plate():
    # vertical gradient teal plate
    img = Image.new("RGB", (S, S))
    px = img.load()
    top, bot = (0x17, 0x4b, 0x50), (0x08, 0x1d, 0x20)
    for y in range(S):
        c = lerp(top, bot, y / (S - 1))
        for x in range(S):
            # fine brushed lines + slight horizontal falloff
            v = (x * 7 + y * 3) % 5 - 2
            px[x, y] = tuple(max(0, min(255, c[i] + v)) for i in range(3))
    mask = Image.new("L", (S, S), 0)
    ImageDraw.Draw(mask).rounded_rectangle([8, 8, S - 8, S - 8], radius=52, fill=255)
    return img, mask


def build(fine=True):
    big = S * (4 if fine else 2) if not fine else S
    img, mask = plate()
    d = ImageDraw.Draw(img)
    cx, cy = S // 2, S // 2 + 2

    # brass skirt ring + knob body (radial gradient pasted through a circle mask)
    def disc(r, inner, outer, cx_=cx, cy_=cy):
        g = radial(r * 2, inner, outer, 0.5, 0.42, 0.62)
        m = Image.new("L", (r * 2, r * 2), 0)
        ImageDraw.Draw(m).ellipse([0, 0, r * 2 - 1, r * 2 - 1], fill=255)
        img.paste(g, (cx_ - r, cy_ - r), m)

    # outer rim shadow
    d.ellipse([cx - 94, cy - 94, cx + 94, cy + 94], fill=(6, 18, 20))
    disc(90, (0xf3, 0xd2, 0x92), (0x6e, 0x45, 0x16))
    disc(84, (0xf7, 0xdd, 0xa4), (0x8a, 0x5a, 0x1e))
    # inner dark cap
    disc(60, (0x1d, 0x5a, 0x60), (0x05, 0x14, 0x16))
    # top gloss on brass ring
    gloss = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    gd = ImageDraw.Draw(gloss)
    gd.arc([cx - 80, cy - 80, cx + 80, cy + 80], start=200, end=320, fill=(255, 244, 214, 150), width=7)
    gloss = gloss.filter(ImageFilter.GaussianBlur(2))
    img.paste(gloss, (0, 0), gloss)
    d = ImageDraw.Draw(img)

    # pointer: ivory tick from the cap toward 1 o'clock
    ang = math.radians(-62)
    r0, r1 = 14, 74
    x0, y0 = cx + r0 * math.cos(ang), cy + r0 * math.sin(ang)
    x1, y1 = cx + r1 * math.cos(ang), cy + r1 * math.sin(ang)
    d.line([x0, y0, x1, y1], fill=(0xec, 0xe4, 0xd2), width=12)
    d.ellipse([cx - 8, cy - 8, cx + 8, cy + 8], fill=(0xec, 0xe4, 0xd2))

    # amber LED
    lx, ly = S - 66, S - 62
    d.ellipse([lx - 20, ly - 20, lx + 20, ly + 20], fill=(0x20, 0x10, 0x05))
    d.ellipse([lx - 15, ly - 15, lx + 15, ly + 15], fill=(0xff, 0xb4, 0x54))
    d.ellipse([lx - 7, ly - 8, lx + 2, ly + 1], fill=(0xff, 0xec, 0xc4))

    # rim highlight
    d.rounded_rectangle([8, 8, S - 8, S - 8], radius=52, outline=(0x3c, 0x8f, 0x8c), width=3)
    full = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    full.paste(img, (0, 0), mask)
    return full


def main():
    master = build()
    sizes = [256, 128, 64, 48, 32, 24, 16]
    frames = []
    for sz in sizes:
        im = master.resize((sz, sz), Image.LANCZOS)
        if sz <= 24:
            # crisp the tiny sizes: boost contrast on the pointer by sharpening
            im = im.filter(ImageFilter.UnsharpMask(radius=1.0, percent=110, threshold=0))
        frames.append(im)
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    master.save(OUT, format="ICO", sizes=[(s, s) for s in sizes], append_images=frames[1:])
    master.save(os.path.join(ROOT, "Assets", "icon-256.png"))
    master.resize((32, 32), Image.LANCZOS).save(os.path.join(ROOT, "Assets", "icon-32.png"))
    print("wrote", OUT, os.path.getsize(OUT), "bytes;", os.path.getsize(os.path.join(ROOT, "Assets", "icon-256.png")), "png")


if __name__ == "__main__":
    main()
