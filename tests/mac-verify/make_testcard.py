#!/usr/bin/env python3
"""Generate a synthetic 1920x1080 test card (colour bars, checkerboard, stripes,
gradient, label). No real people or customer material is used."""
import sys
from PIL import Image, ImageDraw, ImageFont

W, H = 1920, 1080
img = Image.new("RGB", (W, H))
d = ImageDraw.Draw(img)

bars = [(192, 192, 192), (192, 192, 0), (0, 192, 192), (0, 192, 0),
        (192, 0, 192), (192, 0, 0), (0, 0, 192)]
bw = W // len(bars)
for i, c in enumerate(bars):
    d.rectangle([i * bw, 0, (i + 1) * bw - 1, 539], fill=c)

# fine checkerboard (8px) - mosaic turns this into flat grey
for y in range(540, 810, 8):
    for x in range(0, 960, 8):
        if ((x // 8) + (y // 8)) % 2 == 0:
            d.rectangle([x, y, x + 7, y + 7], fill=(255, 255, 255))
# diagonal stripes
for k in range(-270, 960, 24):
    d.line([(960 + k, 540), (960 + k + 270, 810)], fill=(255, 140, 0), width=8)
# horizontal gradient
for x in range(W):
    v = x * 255 // (W - 1)
    d.line([(x, 810), (x, 1079)], fill=(v, 255 - v, 128))

try:
    font = ImageFont.truetype("DejaVuSans-Bold.ttf", 72)
except OSError:
    font = ImageFont.load_default()
d.text((80, 200), "PRIVACY MOSAIC TEST CARD", fill=(0, 0, 0), font=font)
d.text((80, 300), "synthetic / no real footage", fill=(0, 0, 0), font=font)

img.save(sys.argv[1] if len(sys.argv) > 1 else "testcard.png")
