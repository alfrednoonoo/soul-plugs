# Phase 6 mockup 92: Soul TS (docs/phase6-design/ts.md), the EDIT drawer.
#   S2: "Focus" (Attack focus), a blue knob at drawer (320, 96, 76, 99), left of Lowpass, under the
#       latency note's column;
#   S3: a fourth row, "Clip curve", label at drawer (24, 180, 150, 24), dropdown at (170, 180, 150, 24);
#   the drawer's note moves from y 210 to 222, with one line added for the two.
# The drawer is at body (0, 40) at 100 %; drawn on the v1.7.5 screenshots docs/images/ts-edit.png and ts.png (2x).
# Run from the repo root: python design/phase6-mockup-src/ts_focus_clip_mockup.py
from PIL import Image, ImageDraw, ImageFont

S = 2
OX, OY = 0, 226                        # the drawer's top left, 2x
lab = ImageFont.truetype("assets/fonts/Inter-Regular.ttf", 28)
small = ImageFont.truetype("assets/fonts/Inter-Regular.ttf", 22)
BG, GREY, WHITE, BLUE = (38, 38, 38), (141, 141, 141), (255, 255, 255), (53, 152, 219)

src = Image.open("docs/images/ts-edit.png").convert("RGB")
main = Image.open("docs/images/ts.png").convert("RGB")
im = src.copy()
d = ImageDraw.Draw(im)


def at(x, y):
    return OX + x * S, OY + y * S


# Move the note down 12 px (24 at 2x) and add a line.
note = src.crop((40, 640, 1180, 730))
d.rectangle((40, 640, 1180, 730), fill=BG)
im.paste(note, (40, 640 + 24))
nx, ny = at(24, 222)
d.text((nx, ny + 3 * 27 + 4), "Focus keeps Attack off the low end. Clip curve Soft rounds peaks up to +6 dBFS.", font=small, fill=GREY)

# The fourth row, from the Channels row.
row = src.crop((40, 500, 650, 560))
im.paste(row, (40, 500 + 80))
d.rectangle((44, 586, 330, 634), fill=BG)
lx, ly = at(24, 180)
d.text((lx, ly + 24), "Clip curve", font=lab, fill=WHITE, anchor="lm")
dx, dy = at(170, 180)
d.rectangle((dx + 8, dy + 6, dx + 250, dy + 42), fill=(48, 48, 48))
d.text((dx + 16, dy + 24), "Standard", font=lab, fill=WHITE, anchor="lm")

# Focus: Pump's face (pointer at the minimum), turned blue.
face = main.crop((768, 655, 869, 756))
px = face.load()
for y in range(face.size[1]):
    for x in range(face.size[0]):
        r, g, b = px[x, y]
        if r > b + 60:                         # the orange pointer
            k = r / 241.0
            px[x, y] = (int(53 * k), int(152 * k), int(219 * k))
cx = OX + (320 + 38) * S
d.text((cx, 436), "Focus", font=lab, fill=WHITE, anchor="mm")
im.paste(face, (cx - 50, 465))
d.text((cx, 593), "Off", font=lab, fill=BLUE, anchor="mm")

im.save("reference/phase6/92__ts_p6_focus_clip_mockup.png")
print("wrote mockup 92")
