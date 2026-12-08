# Phase 6 mockup 79: Soul Comp, P6-COMP-S5's "Follow GR" knob in the EDIT drawer's Character tab
# (docs/phase6-design/comp.md). Drawn on the v1.7.5 screenshot docs/images/comp-character.png (2x):
# the Drive knob's block is copied 116 px (1x) to its right, at drawer (140, 146, 90, 123), its arc
# removed and its face turned to the minimum, and the label and value replaced.
# Run from the repo root: python design/phase6-mockup-src/comp_follow_mockup.py
from PIL import Image, ImageDraw, ImageFont

SRC = "docs/images/comp-character.png"
OUT = "reference/phase6/79__comp_p6_follow_mockup.png"
BG = (38, 38, 38)
TEXT = (255, 255, 255)
TEAL = (0, 169, 133)

im = Image.open(SRC).convert("RGB")

# Drive's block in the screenshot (2x): drawer origin (424, 638), knob at drawer (24, 146, 90, 123).
block = (472, 930, 652, 1176)
centre = (562, 1060)
radius = 62
dx = 2 * (140 - 24)

copy = im.crop(block)
im.paste(copy, (block[0] + dx, block[1]))

# Remove the arc: everything outside the face in the knob's square, down to the value text.
nx, ny = centre[0] + dx, centre[1]
d = ImageDraw.Draw(im)
mask = Image.new("L", im.size, 0)
md = ImageDraw.Draw(mask)
md.ellipse((nx - 86, ny - 86, nx + 86, ny + 86), fill=255)
md.ellipse((nx - radius - 1, ny - radius - 1, nx + radius + 1, ny + radius + 1), fill=0)
im.paste(Image.new("RGB", im.size, BG), (0, 0), mask)

# The face turned from 6 dB (a quarter of 300 degrees) back to the minimum.
face = im.crop((nx - radius - 2, ny - radius - 2, nx + radius + 3, ny + radius + 3))
face = face.rotate(75, resample=Image.BICUBIC, fillcolor=BG)
fmask = Image.new("L", face.size, 0)
ImageDraw.Draw(fmask).ellipse((1, 1, face.size[0] - 2, face.size[1] - 2), fill=255)
im.paste(face, (nx - radius - 2, ny - radius - 2), fmask)

# Label and value.
d = ImageDraw.Draw(im)
d.rectangle((block[0] + dx - 20, 935, block[2] + dx + 20, 975), fill=BG)
d.rectangle((block[0] + dx - 20, 1140, block[2] + dx + 20, 1176), fill=BG)
label = ImageFont.truetype("assets/fonts/Inter-Regular.ttf", 28)
value = ImageFont.truetype("assets/fonts/Inter-Regular.ttf", 28)
d.text((nx, 956), "Follow GR", font=label, fill=TEXT, anchor="mm")
d.text((nx, 1161), "0 %", font=value, fill=TEAL, anchor="mm")

im.save(OUT)
print("wrote", OUT)
