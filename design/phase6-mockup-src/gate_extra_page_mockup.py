# Phase 6 mockup 91: Soul Gate (docs/phase6-design/gate.md). The EDIT drawer gets two pages, General
# (today's drawer, unchanged) and Extra, chosen by a segment in the drawer's header at drawer
# (90, 13, 150, 22). Extra holds:
#   left, as the Ceiling row: "Filter slope" (GATE-11) at drawer (18, 50) with its dropdown at
#         (108, 50, 120, 24); "Lookahead" length (GATE-14) at (18, 86) / (108, 86, 120, 24); a note at
#         (18, 122, 220, 44);
#   right, at Ratio's and De-bleed's places: "Knee" (S5) at (296, 40, 90, 99) and "Hit decay" (GATE-10)
#         at (396, 40, 90, 99); a note at (300, 170, 190, 44), where De-bleed's note sits.
# The drawer is at body (120, 359) at 100 %; drawn on the v1.7.5 screenshot docs/images/gate-drawer.png (2x).
# Run from the repo root: python design/phase6-mockup-src/gate_extra_page_mockup.py
from PIL import Image, ImageDraw, ImageFont

S = 2
OX, OY = 240, 718                      # the drawer's top left, 2x
lab = ImageFont.truetype("assets/fonts/Inter-Regular.ttf", 28)
small = ImageFont.truetype("assets/fonts/Inter-Regular.ttf", 22)
seg = ImageFont.truetype("assets/fonts/Inter-Regular.ttf", 22)
BG, WELL, GREY, WHITE, YELLOW = (38, 38, 38), (20, 20, 20), (141, 141, 141), (255, 255, 255), (241, 195, 21)


def at(x, y):
    return OX + x * S, OY + y * S


src = Image.open("docs/images/gate-drawer.png").convert("RGB")
im = src.copy()
d = ImageDraw.Draw(im)

# Clear the General page's content, keeping the header (EDIT, Done).
d.rectangle((OX + 8, OY + 76, OX + 1004, OY + 452), fill=BG)

# The page segment.
x0, y0 = at(90, 13)
d.rounded_rectangle((x0, y0, x0 + 300, y0 + 44), radius=8, fill=WELL)
d.rounded_rectangle((x0 + 152, y0 + 4, x0 + 296, y0 + 40), radius=6, fill=YELLOW)
d.text((x0 + 76, y0 + 22), "General", font=seg, fill=GREY, anchor="mm")
d.text((x0 + 224, y0 + 22), "Extra", font=seg, fill=(38, 38, 38), anchor="mm")

# Two dropdowns, from the Ceiling dropdown.
drop = src.crop((456, 1096, 697, 1145))
for (row, label, value) in ((50, "Filter slope", "12 dB/oct"), (86, "Lookahead", "50 ms")):
    lx, ly = at(18, row)
    d.text((lx, ly + 24), label, font=lab, fill=WHITE, anchor="lm")
    dx, dy = at(108, row)
    im.paste(drop, (dx, dy))
    d.rectangle((dx + 8, dy + 6, dx + 190, dy + 42), fill=(48, 48, 48))
    d.text((dx + 16, dy + 24), value, font=lab, fill=WHITE, anchor="lm")
nx, ny = at(18, 124)
for i, line in enumerate(("Filter slope steepens Lowpass and Highpass.", "Lookahead sets the latency when it's on:",
                          "10 ms suits drums.")):
    d.text((nx, ny + i * 27), line, font=small, fill=GREY)

# Two knobs at Ratio's and De-bleed's places, from De-bleed's face (pointer at the minimum), turned yellow.
face = src.crop((1072, 846, 1172, 946))
px = face.load()
for y in range(face.size[1]):
    for x in range(face.size[0]):
        r, g, b = px[x, y]
        if b > r + 50:                        # the blue pointer
            k = b / 219.0
            px[x, y] = (int(241 * k), int(195 * k), int(21 * k))
for (x, name, value) in ((296, "Knee", "0.0 dB"), (396, "Hit decay", "0 %")):
    cx = OX + (x + 45) * S
    d.text((cx, OY + 97), name, font=lab, fill=WHITE, anchor="mm")
    im.paste(face, (cx - 50, OY + 128))
    d.text((cx, OY + 255), value, font=lab, fill=YELLOW, anchor="mm")
nx, ny = at(300, 160)
for i, line in enumerate(("Knee rounds the expander's corner", "(Ratio under inf:1). Hit decay gives",
                          "louder hits a longer release.")):
    d.text((nx, ny + i * 27), line, font=small, fill=GREY)

im.save("reference/phase6/91__gate_p6_extra_page_mockup.png")
print("wrote mockup 91")
