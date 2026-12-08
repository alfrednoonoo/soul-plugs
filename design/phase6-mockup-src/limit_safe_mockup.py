# Phase 6 mockups 89 and 90: Soul Limit (docs/phase6-design/limit.md).
# 89, the main page: S5's fourth Style, Safe, appended to the Style switch, which grows from (52, rowY + 1,
#     172, 24) to 228 wide (Auto to target stays at x 290); and LIMIT-10's "Coupled" checkbox in the BANDS
#     header at panel (192, 7, 84, 20), between the band count and Crossover.
# 90, the EDIT drawer: S6's Shape knob under Clip, at drawer (556, 364, 76, 92), Clip's size.
# Drawn on the v1.7.5 screenshots docs/images/limit.png and limit-edit.png (2x).
# Run from the repo root: python design/phase6-mockup-src/limit_safe_mockup.py
from PIL import Image, ImageDraw, ImageFont

S = 2
seg = ImageFont.truetype("assets/fonts/Inter-Regular.ttf", 26)
lab = ImageFont.truetype("assets/fonts/Inter-Regular.ttf", 24)

# ---- 89
im = Image.open("docs/images/limit.png").convert("RGB")
d = ImageDraw.Draw(im)
dense = im.crop((330, 168, 449, 217))               # the Dense segment and the switch's right end
im.paste(dense, (440, 168))
fill = im.getpixel((450, 180))
d.rectangle((452, 176, 548, 210), fill=fill)       # the copied "Dense" text
d.text((496, 192), "Safe", font=seg, fill=(141, 141, 141), anchor="mm")
box = im.crop((505, 1219, 535, 1249))               # the unchecked "Listen to removed" box
bx, by = (119 + 192) * S, (285 + 7) * S
im.paste(box, (bx, by + 5))
d.text((bx + 40, by + 20), "Coupled", font=seg, fill=(255, 255, 255), anchor="lm")
im.save("reference/phase6/89__limit_p6_safe_coupled_mockup.png")

# ---- 90
im = Image.open("docs/images/limit-edit.png").convert("RGB")
d = ImageDraw.Draw(im)
face = im.crop((1146, 768, 1231, 853)).rotate(75, resample=Image.BICUBIC)   # Clip's face, pointer turned to 0
mask = Image.new("L", face.size, 0); ImageDraw.Draw(mask).ellipse((2, 2, face.size[0] - 3, face.size[1] - 3), fill=255)
red = im.getpixel((1160, 889))
for x in range(1150, 1230):
    p = im.getpixel((x, 889))
    if p[0] > 200 and p[1] < 120: red = p; break
cx = 1188; top = 1094 - 184 + 40                             # Clip's label sits 25 px (2x) under its top; the same here
d.text((cx, top + 21), "Shape", font=lab, fill=(255, 255, 255), anchor="mm")
im.paste(face, (cx - face.size[0] // 2, top + 100 - face.size[1] // 2), mask)
d.text((cx, top + 179), "0 %", font=lab, fill=red, anchor="mm")
im.save("reference/phase6/90__limit_p6_clip_shape_mockup.png")
print("wrote mockups 89 and 90")
