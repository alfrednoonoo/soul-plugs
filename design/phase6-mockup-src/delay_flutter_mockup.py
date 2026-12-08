# Phase 6 mockups 85 and 86: Soul Delay (docs/phase6-design/delay.md).
# 85: the Motion page with P6-DELAY-8's Flutter, a small knob in the Character card's free space right of
#     Amount, at tap-editor (controlsCardX + 78, cardY + 58, 62, 78) = window (285, 361, 62, 78).
# 86: the EDIT drawer with S2's "Nudge repeats off the grid" checkbox at drawer (340, 178, 240, 20); the
#     drawer starts at window y 265.
# Drawn on the v1.7.5 screenshots docs/images/delay-motion.png and delay-edit.png (2x).
# Run from the repo root: python design/phase6-mockup-src/delay_flutter_mockup.py
from PIL import Image, ImageDraw, ImageFont

S = 2
font = ImageFont.truetype("assets/fonts/Inter-Regular.ttf", 22)
big = ImageFont.truetype("assets/fonts/Inter-Regular.ttf", 26)

# ---- 85
im = Image.open("docs/images/delay-motion.png").convert("RGB")
d = ImageDraw.Draw(im)
yellow = im.getpixel((1000, 784))           # the Random value's colour
for x in range(990, 1050):
    for y in range(772, 796):
        p = im.getpixel((x, y))
        if p[0] > 200 and p[1] > 150 and p[2] < 80:
            yellow = p
            break
cx = (285 + 31) * S
face = im.crop((1236, 660, 1324, 748)).resize((70, 70), Image.LANCZOS)   # Diffusion at 0 %, scaled to Amount's size
im.paste(face, (cx - 35, 778 - 35))
d.text((cx, 720), "Flutter", font=font, fill=(255, 255, 255), anchor="mm")
d.text((cx, 836), "0 %", font=font, fill=yellow, anchor="mm")
im.save("reference/phase6/85__delay_p6_flutter_mockup.png")

# ---- 86
src = Image.open("docs/images/delay-motion.png").convert("RGB")
box = src.crop((588, 902, 618, 932))        # the unchecked "Saturate feedback" box
im = Image.open("docs/images/delay-edit.png").convert("RGB")
d = ImageDraw.Draw(im)
x, y = 340 * S, (265 + 178) * S
im.paste(box, (x, y + 5))
d.text((x + 44, y + 20), "Nudge repeats off the grid", font=big, fill=(255, 255, 255), anchor="lm")
im.save("reference/phase6/86__delay_p6_off_grid_mockup.png")
print("wrote mockups 85 and 86")
