# Phase 6 mockup 96: Soul Kicker (docs/phase6-design/kicker.md), the EDIT drawer's Main page.
#   Left, Sub mode, S2: a Lookahead dropdown (Off / 5 / 10 / 20 ms) beside Mono sub, label at drawer (150, 190),
#     dropdown (222, 190, 70, 24), styled as Clip oversampling's on the Duck and clip page.
#   Right, Boost mode, S5: the Length knob is Boost length (as Freq and Cutoff share a place on the main page);
#     the rest of the Sub group stays dimmed, as today.
# Drawn on the v1.7.5 screenshots docs/images/kicker-sub-edit.png and kicker-edit.png (2x; the drawer's
# origin is at (0, 146)). Run from the repo root: python design/phase6-mockup-src/kicker_lookahead_length_mockup.py
from PIL import Image, ImageDraw, ImageFont

lab = ImageFont.truetype("assets/fonts/Inter-Regular.ttf", 26)
cap = ImageFont.truetype("assets/fonts/Inter-Regular.ttf", 24)
GREY, WHITE, BG = (141, 141, 141), (255, 255, 255), (38, 38, 38)
OX, OY = 0, 146


def at(x, y):
    return (OX + 2 * x, OY + 2 * y)


sub = Image.open("docs/images/kicker-sub-edit.png").convert("RGB")
duck = Image.open("docs/images/kicker-duck-edit.png").convert("RGB")
d = ImageDraw.Draw(sub)
# Lookahead: grey label, then Clip oversampling's dropdown with "Off"
x, y = at(150, 190)
d.text((x, y + 24), "Lookahead", font=lab, fill=GREY, anchor="lm")
box = duck.crop((368, 804, 508, 852))
bx, by = at(222, 190)
sub.paste(box, (bx, by))
d.rectangle((bx + 12, by + 8, bx + 90, by + 40), fill=duck.getpixel((372, 808)))
d.text((bx + 16, by + 24), "Off", font=lab, fill=WHITE, anchor="lm")

boost = Image.open("docs/images/kicker-edit.png").convert("RGB")
# dim the Sub group except Length: Make-room knob and its label, the Make-room and Invert sub checkboxes
for region in ((160, 650, 310, 790), (306, 668, 520, 770)):
    r = boost.crop(region)
    boost.paste(Image.blend(r, Image.new("RGB", r.size, BG), 0.6), region[:2])

W, H = sub.size
out = Image.new("RGB", (2 * W + 40, H + 70), (20, 20, 20))
out.paste(sub, (0, 70)); out.paste(boost, (W + 40, 70))
o = ImageDraw.Draw(out)
o.text((20, 35), "Sub mode: Lookahead beside Mono sub", font=cap, fill=(200, 200, 200), anchor="lm")
o.text((W + 60, 35), "Boost mode: Length is Boost length; the Sub group dimmed", font=cap, fill=(200, 200, 200), anchor="lm")
out.save("reference/phase6/96__kicker_p6_lookahead_length_mockup.png")
print("wrote mockup 96")
