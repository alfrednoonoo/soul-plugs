# Phase 6 mockup 87: Soul Harmony's EDIT drawer with P6-HARMONY-8's per-voice Formant knobs and S3's
# Follow vibrato (docs/phase6-design/harmony.md, sections 2 and 3). Drawn on the v1.7.5 screenshot
# docs/images/harmony-edit.png (2x). The drawer starts at window y 113 (HarmonyEditor.cpp: displayY - 4).
# New, in drawer coordinates: the title "VOICE FORMANTS" at (24, 308); Soprano, Alto, Tenor knobs at
# (24 + 80 i, 326, 76, 99), Lag's size; Follow vibrato at (390, 326, 100, 99).
# Run from the repo root: python design/phase6-mockup-src/harmony_formant_mockup.py
import math
from PIL import Image, ImageDraw, ImageFont

S = 2
DRAWER_Y = 113
label = ImageFont.truetype("assets/fonts/Inter-Regular.ttf", 28)
value = ImageFont.truetype("assets/fonts/Inter-Regular.ttf", 28)
title = ImageFont.truetype("assets/fonts/Inter-SemiBold.ttf", 22)

main = Image.open("docs/images/harmony.png").convert("RGB")
face = main.crop((45, 856, 134, 945))                   # Formant at 0.0 st: no arc, pointer at the top
purple = (111, 108, 242)

im = Image.open("docs/images/harmony-edit.png").convert("RGB")
d = ImageDraw.Draw(im)

def knob(cx_1x, top_1x, name, text, rotate_to=None):
    cx = cx_1x * S; top = (top_1x + DRAWER_Y) * S
    d.text((cx, top + 17), name, font=label, fill=(255, 255, 255), anchor="mm")
    cy = top + 95
    if rotate_to is None:
        im.paste(face, (cx - 44, cy - 44))
    else:
        # rotate the face so the pointer sits at the value, and paste it through a round mask
        f = face.rotate(-rotate_to, resample=Image.BICUBIC)
        mask = Image.new("L", f.size, 0)
        ImageDraw.Draw(mask).ellipse((2, 2, f.size[0] - 3, f.size[1] - 3), fill=255)
        im.paste(f, (cx - 44, cy - 44), mask)
    if rotate_to is not None:
        # the value arc: 300 degrees from 7 o'clock, as far as the pointer
        r = 50
        d.arc((cx - r, cy - r, cx + r, cy + r), start=120, end=120 + 150 + rotate_to, fill=purple, width=5)
    d.text((cx, top + 175), text, font=value, fill=purple, anchor="mm")

d.text((24 * S, (308 + DRAWER_Y) * S), "VOICE FORMANTS", font=title, fill=(141, 141, 141), anchor="lm")
for i, name in enumerate(("Soprano", "Alto", "Tenor")):
    knob(24 + 80 * i + 38, 326, name, "0.0 st")
knob(390 + 50, 326, "Follow vibrato", "100 %", rotate_to=150)

im.save("reference/phase6/87__harmony_p6_formants_mockup.png")
print("wrote reference/phase6/87__harmony_p6_formants_mockup.png")
