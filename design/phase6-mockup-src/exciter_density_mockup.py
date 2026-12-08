# Phase 6 mockup 81: Soul Exciter, the EDIT drawer's Main page with P6-EXCITER-S2 (Density) and
# P6-EXCITER-S3 (Harmonics only) (docs/phase6-design/exciter.md, section 6).
# Drawn on the v1.7.5 screenshot docs/images/exciter-edit.png (2x). Both drawer pages are full, and a third
# tab doesn't fit beside Done in the 264 px drawer, so the Main page's right column takes Density where
# Auto gain is today (drawer 142, 222, 90, 99, the Ceiling knob's size), and the two checkboxes share one
# row under them at drawer y 332: Auto gain under Ceiling (x 32), Harmonics only at x 136.
# Run from the repo root: python design/phase6-mockup-src/exciter_density_mockup.py
from PIL import Image, ImageDraw, ImageFont

SRC = "docs/images/exciter-edit.png"
OUT = "reference/phase6/81__exciter_p6_density_mockup.png"
BG = (38, 38, 38)
TEXT = (255, 255, 255)
RED = (231, 77, 61)

S = 2
HEADER = 73

def at(x, y):
    return (x * S, (HEADER + y) * S)

im = Image.open(SRC).convert("RGB")
BG = im.getpixel(at(250, 300))  # the drawer's own fill, measured

# Pieces from the screenshot before anything is cleared.
cx, cy = at(32, 222)
ceiling = im.crop((cx, cy, cx + 90 * S, cy + 99 * S))
ax, ay = at(140, 262)
auto = im.crop((ax, ay, ax + 112 * S, ay + 20 * S))
box = im.crop((ax, ay, ax + 18 * S, ay + 20 * S))  # the empty box alone

d = ImageDraw.Draw(im)

# Clear the right column under the Oversampling row, where Auto gain is today.
x0, y0 = at(134, 216)
x1, y1 = at(264, 359)
d.rectangle((x0, y0, x1 - 1, y1 - 1), fill=BG)

# Density: the Ceiling knob's block, its teal turned to Exciter's red, relabelled.
knob = ceiling.copy()
px = knob.load()
for y in range(knob.size[1]):
    for x in range(knob.size[0]):
        r, g, b = px[x, y]
        if g > r + 40 and g > b + 20:      # teal pixels: keep their brightness, take the red hue
            t = g / 169.0
            px[x, y] = (min(255, int(RED[0] * t)), min(255, int(RED[1] * t)), min(255, int(RED[2] * t)))
kd = ImageDraw.Draw(knob)
kd.rectangle((0, 0, knob.size[0], 40), fill=BG)
kd.rectangle((0, knob.size[1] - 44, knob.size[0], knob.size[1]), fill=BG)
label_font = ImageFont.truetype("assets/fonts/Inter-Regular.ttf", 28)
kd.text((knob.size[0] // 2, 17), "Density", font=label_font, fill=TEXT, anchor="mm")
kd.text((knob.size[0] // 2, knob.size[1] - 22), "0 %", font=label_font, fill=RED, anchor="mm")
im.paste(knob, at(142, 222))

# The checkbox row under Ceiling and Density.
im.paste(BG, (*at(32, 332), *at(32 + 112, 332 + 20)))
im.paste(auto, at(30, 332))
im.paste(box, at(134, 332))
d.text((at(155, 342)[0], at(155, 342)[1]), "Harmonics only", font=label_font, fill=TEXT, anchor="lm")

im.save(OUT)
print("wrote", OUT)
