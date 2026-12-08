# Phase 6 mockup 95: Soul FIR (docs/phase6-design/fir.md), EQ mode.
#   S5: the realised curve, what the engine applies at the FFT size, drawn as a dashed light-purple line over
#       the drawn (editable) curve, with "heard" added to the legend. Shown on a drawn 1/6-octave -12 dB cut
#       at 60 Hz, which is heard at -6.9 dB at 4096 points (round 2's model 5, with S4).
#   S4: Reduce artifacts greyed in EQ mode (its tooltip says why).
# Drawn on the v1.7.5 screenshot docs/images/fir-eq.png (2x). Graph: 50 Hz at x 262, 128 px an octave;
# 0 dB at y 321, 2.875 px a dB. Run from the repo root: python design/phase6-mockup-src/fir_realised_curve_mockup.py
import math
from PIL import Image, ImageDraw, ImageFont

lab = ImageFont.truetype("assets/fonts/Inter-Regular.ttf", 22)
big = ImageFont.truetype("assets/fonts/Inter-Regular.ttf", 28)
ABOVE, BELOW, ZERO = (38, 38, 38), (55, 46, 59), (79, 70, 83)
PURPLE, LIGHT, GREY = (154, 89, 181), (222, 196, 236), (141, 141, 141)

im = Image.open("docs/images/fir-eq.png").convert("RGB")
orig = im.copy()
d = ImageDraw.Draw(im)
x60 = 262 + 128 * math.log2(60 / 50)
PX_DB = 2.875


def curve_y(x):                                     # the drawn curve's centre in the screenshot
    ys = [y for y in range(300, 345) if orig.getpixel((x, y))[2] > 150 and orig.getpixel((x, y))[0] > 120]
    return sum(ys) / len(ys) if ys else 312.0


base = {x: curve_y(x) for x in range(95, 1366)}


def notch(x, depth, fwhm):
    return base[x] + depth * PX_DB * math.exp(-0.5 * ((x - x60) / (fwhm / 2.355)) ** 2)


drawn = [(x, notch(x, 12.0, 21.0)) for x in range(220, 400)]
heard = [(x, notch(x, 6.9, 40.0)) for x in range(95, 1366)]
for x, y in drawn:                                  # repaint the columns under the new curve
    for yy in range(300, 360):
        c = ABOVE if yy < base[x] else (ZERO if yy in (320, 321) else BELOW)
        im.putpixel((x, yy), c)
d.line(drawn, fill=PURPLE, width=4)
for i in range(0, len(heard) - 1, 9):              # dashed
    d.line(heard[i:i + 5], fill=LIGHT, width=3)
for cx, cy in ((559, 332), (1016, 316), (1271, 309), (349, base[349]), (x60, notch(int(x60), 12.0, 21.0))):   # curve points: white, purple ring
    d.ellipse((cx - 12, cy - 12, cx + 12, cy + 12), fill=PURPLE)
    d.ellipse((cx - 8, cy - 8, cx + 8, cy + 8), fill=(255, 255, 255))

# legend: "heard" before "input"
lx = 925
for i in range(3):
    d.line((lx + i * 8, 267, lx + i * 8 + 4, 267), fill=LIGHT, width=4)
d.text((lx + 30, 267), "heard", font=lab, fill=GREY, anchor="lm")

# FFT size 4096
d.rectangle((1094, 712, 1240, 742), fill=im.getpixel((1100, 708)))
d.text((1098, 727), "4096", font=big, fill=(255, 255, 255), anchor="lm")

# Reduce artifacts greyed
box = (1080, 774, 1310, 808)
region = im.crop(box)
bg = im.getpixel((1070, 790))
im.paste(Image.blend(region, Image.new("RGB", region.size, bg), 0.6), box[:2])

im.save("reference/phase6/95__fir_p6_realised_curve_mockup.png")
print("wrote mockup 95")
