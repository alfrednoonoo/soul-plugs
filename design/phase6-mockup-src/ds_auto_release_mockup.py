# Phase 6 mockup 93: Soul DS (docs/phase6-design/ds.md), the EDIT drawer.
#   S3: an "Auto release" checkbox at drawer (420, 62, 160, 20), right of the Lookahead row, with a note
#       under it at (420, 88, 230, 44);
#   DS-7: the Lookahead dropdown gains "10 ms" and "15 ms" (its list, not drawn).
# The drawer is at body (0, 40) at 100 %; drawn on the v1.7.5 screenshots docs/images/ds-edit.png and ds.png (2x).
# Run from the repo root: python design/phase6-mockup-src/ds_auto_release_mockup.py
from PIL import Image, ImageDraw, ImageFont

S = 2
OX, OY = 0, 226
lab = ImageFont.truetype("assets/fonts/Inter-Regular.ttf", 28)
small = ImageFont.truetype("assets/fonts/Inter-Regular.ttf", 22)
BG, GREY, WHITE = (38, 38, 38), (141, 141, 141), (255, 255, 255)

im = Image.open("docs/images/ds-edit.png").convert("RGB")
main = Image.open("docs/images/ds.png").convert("RGB")
d = ImageDraw.Draw(im)

box = main.crop((348, 874, 380, 906))
px = box.load()
for y in range(box.size[1]):
    for x in range(box.size[0]):
        if px[x, y] == (48, 48, 48):
            px[x, y] = BG
bx, by = OX + 420 * S, OY + 62 * S
im.paste(box, (bx, by + 4))
d.text((bx + 46, by + 20), "Auto release", font=lab, fill=WHITE, anchor="lm")
for i, line in enumerate(("Lets go sooner after a short sibilant, such", "as a \"t\": a quarter of Release at 20 ms",
                          "or less, all of it from 80 ms.")):
    d.text((OX + 420 * S, OY + 88 * S + i * 27), line, font=small, fill=GREY)

im.save("reference/phase6/93__ds_p6_auto_release_mockup.png")
print("wrote mockup 93")
