# Phase 6 mockup 88: Soul MultiComp's EDIT drawer split into two pages, General and Band 2 (the selected
# band), for S6 (Crest), S7 (Adaptive) and S8 (Detector: Normal or Optical) per band
# (docs/phase6-design/multicomp.md, section 6). Drawn on the v1.7.5 screenshot docs/images/multicomp-edit.png
# (2x), showing the Band page. The drawer starts at window y 280 (MultiCompEditor.cpp: tabRowY - 2).
# In drawer coordinates: the page switch at (90, 12, 150, 22); Detector label (24, 60, 80, 24) and dropdown
# (110, 60, 130, 24); Crest (300, 40, 70, 99); Adaptive (380, 40, 70, 99). The detector EQ section stays
# where it is today. The General page is today's drawer without the detector EQ section.
# Run from the repo root: python design/phase6-mockup-src/multicomp_band_page_mockup.py
from PIL import Image, ImageDraw, ImageFont, ImageOps

S = 2
DY = 280
reg = ImageFont.truetype("assets/fonts/Inter-Regular.ttf", 26)
lab = ImageFont.truetype("assets/fonts/Inter-Regular.ttf", 28)

im = Image.open("docs/images/multicomp-edit.png").convert("RGB")
d = ImageDraw.Draw(im)
bg = im.getpixel((600, 650))

def at(x, y):
    return (x * S, (y + DY) * S)

# take the pieces first
switch = im.crop((102, 224, 398, 260))
lp_knob = im.crop((282, 915, 402, 1035))           # LP at Off: full arc, pointer at 5 o'clock
hp_face = im.crop((146, 931, 234, 1019))           # HP's face, inside its arc
dropdown = im.crop((964, 1006, 1220, 1050))        # a slope dropdown
purple = im.getpixel((160, 1055))
for x in range(140, 240):
    p = im.getpixel((x, 1055))
    if p[0] > 120 and p[2] > 150 and p[1] < 110:
        purple = p; break

# clear the General page's controls (the detector EQ section stays)
for box in ((40, 670, 470, 800), (620, 660, 1245, 1180)):
    d.rectangle(box, fill=bg)

# the page switch: Band 2 selected (the switch flipped, so the lighter half is on the right)
sw = ImageOps.mirror(switch)
sd = ImageDraw.Draw(sw)
w, h = sw.size
left_bg = sw.getpixel((10, h // 2)); right_bg = sw.getpixel((w - 10, h // 2))
sd.rectangle((4, 4, w // 2 - 8, h - 5), fill=left_bg)
sd.rectangle((w // 2 + 8, 4, w - 5, h - 5), fill=right_bg)
sw = sw.resize((300, 44))
im.paste(sw, at(90, 12))
sx, sy = at(90, 12)
d.text((sx + 75, sy + 22), "General", font=reg, fill=(141, 141, 141), anchor="mm")
d.text((sx + 225, sy + 22), "Band 2", font=reg, fill=(255, 255, 255), anchor="mm")

# Detector: Normal / Optical
d.text((at(24, 72)[0], at(24, 72)[1]), "Detector", font=lab, fill=(255, 255, 255), anchor="lm")
dd = dropdown.copy(); ImageDraw.Draw(dd).rectangle((10, 6, 200, 38), fill=dd.getpixel((5, 22)))
dd = dd.resize((260, 48))
im.paste(dd, at(110, 60))
d.text((at(110, 72)[0] + 18, at(110, 72)[1]), "Normal", font=reg, fill=(255, 255, 255), anchor="lm")

def knob(x, name, piece, value, face_only=False):
    cx = (x + 35) * S; top = (40 + DY) * S
    d.text((cx, top + 17), name, font=lab, fill=(255, 255, 255), anchor="mm")
    cy = top + 95
    if face_only:
        m = Image.new("L", piece.size, 0); ImageDraw.Draw(m).ellipse((1, 1, piece.size[0] - 2, piece.size[1] - 2), fill=255)
        im.paste(piece, (cx - piece.size[0] // 2, cy - piece.size[1] // 2), m)
    else:
        im.paste(piece, (cx - piece.size[0] // 2, cy - piece.size[1] // 2))
    d.text((cx, top + 175), value, font=lab, fill=purple, anchor="mm")

knob(300, "Crest", lp_knob, "Off")
knob(380, "Adaptive", hp_face, "0 %", face_only=True)

im.save("reference/phase6/88__multicomp_p6_band_page_mockup.png")
print("wrote reference/phase6/88__multicomp_p6_band_page_mockup.png")
