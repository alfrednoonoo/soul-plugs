# Phase 6 mockup 94: Soul EQ (docs/phase6-design/eq.md), the EDIT drawer.
#   S5: a fifth row in the first column, "Bell shape", label at drawer (24, row 4) and dropdown at
#       (124, row 4, 110, 24), rows at 52 + 34 x index: row 4 is y 188, beside Analyzer's Channel row;
#   EQ-6: FIR length's list gains 32768 and 65536 (not drawn).
# Drawn on the v1.7.5 screenshot docs/images/eq-edit.png (2x), where the drawer's top is at y 834.
# Run from the repo root: python design/phase6-mockup-src/eq_bell_shape_mockup.py
from PIL import Image, ImageDraw, ImageFont

S = 2
OY = 834
lab = ImageFont.truetype("assets/fonts/Inter-Regular.ttf", 28)
WHITE = (255, 255, 255)

im = Image.open("docs/images/eq-edit.png").convert("RGB")
d = ImageDraw.Draw(im)
y = OY + (52 + 4 * 34) * S
# The Oversampling row's label and dropdown, copied down to row 4, then relabelled.
row = im.crop((40, OY + (52 + 2 * 34) * S - 4, 470, OY + (52 + 2 * 34) * S + 52))
im.paste(row, (40, y - 4))
bg = im.getpixel((44, y + 2))
d.rectangle((44, y + 2, 240, y + 46), fill=bg)
d.text((48, y + 24), "Bell shape", font=lab, fill=WHITE, anchor="lm")
fill = im.getpixel((256, y + 10))
d.rectangle((256, y + 6, 430, y + 42), fill=fill)
d.text((264, y + 24), "Constant", font=lab, fill=WHITE, anchor="lm")
im.save("reference/phase6/94__eq_p6_bell_shape_mockup.png")
print("wrote mockup 94")
