# Phase 6 mockup 80: Soul Sature, a third EDIT drawer tab, "Response", for P6-SATURE-S2 (Response),
# S4 (Head bump), S3 (Dynamic) and P6-SATURE-6 (Drift) (docs/phase6-design/sature.md).
# Drawn on the v1.7.5 screenshot docs/images/sature-edit.png (2x). The drawer's tab group grows from
# two tabs to three at the same tab width (105 px at 1x); the page below the tabs is cleared and four
# copies of the drawer's Offset knob (70 x 99, its 12 o'clock face for bipolar Response, turned to the
# minimum for the others) are placed in a row, with a note under each in the drawer's note style.
# Type is Tape in the screenshot, so Dynamic (Tube only) is drawn disabled, as the outer bands' knobs
# are when their band is off.
# Run from the repo root: python design/phase6-mockup-src/sature_response_mockup.py
from PIL import Image, ImageDraw, ImageFont

SRC = "docs/images/sature-edit.png"
OUT = "reference/phase6/80__sature_p6_response_mockup.png"
BG = (38, 38, 38)
GROUP = (20, 20, 20)
SELECTED = (66, 66, 66)
TEXT = (255, 255, 255)
SECONDARY = (141, 141, 141)
ORANGE = (240, 126, 38)

S = 2                      # the screenshot's scale
DRAWER = (0, (73 + 40) * S)  # header 73, drawer at body y 40

def at(x, y):
    return (DRAWER[0] + x * S, DRAWER[1] + y * S)

im = Image.open(SRC).convert("RGB")

# The Offset knob's block (drawer 26, 245, 70, 99) and its face.
bx, by = at(26, 245)
block = im.crop((bx, by, bx + 70 * S, by + 99 * S))
# The face, measured on the screenshot: centre (121.5, 811.5), radius 42 (2x).
radius = 42
fcx, fcy = 70, 96   # inside the block

d = ImageDraw.Draw(im)

# Clear the page under the tabs.
x0, y0 = at(0, 45)
x1, y1 = at(656, 392 - 40 + 10)
d.rectangle((x0, y0, x1 - 1, min(y1, im.size[1]) - 1), fill=BG)

# Three tabs: the group, then the selected one.
tx, ty = at(120, 13)
tw, th = 105 * S, 22 * S
d.rounded_rectangle((tx - 4, ty - 4, tx + 3 * tw + 4, ty + th + 4), radius=6, fill=GROUP)
d.rounded_rectangle((tx + 2 * tw + 2, ty, tx + 3 * tw - 2, ty + th), radius=4, fill=SELECTED)
tab_font = ImageFont.truetype("assets/fonts/Inter-Medium.ttf", 23)
for k, name in enumerate(("Shape", "Tone and stereo", "Response")):
    d.text((tx + k * tw + tw // 2, ty + th // 2), name, font=tab_font, fill=TEXT if k == 2 else SECONDARY, anchor="mm")

label_font = ImageFont.truetype("assets/fonts/Inter-Regular.ttf", 27)
value_font = ImageFont.truetype("assets/fonts/Inter-Regular.ttf", 27)
note_font = ImageFont.truetype("assets/fonts/Inter-Regular.ttf", 22)

def knob(x, y, label, value, turn, notes, enabled=True):
    px, py = at(x, y)
    copy = block.copy()
    cd = ImageDraw.Draw(copy)
    # Label and value areas cleared, then the face turned (degrees counter-clockwise).
    cd.rectangle((0, 0, copy.size[0], 34), fill=BG)
    cd.rectangle((0, copy.size[1] - 40, copy.size[0], copy.size[1]), fill=BG)
    if turn:
        r = radius + 2
        face = copy.crop((fcx - r, fcy - r, fcx + r + 1, fcy + r + 1)).rotate(turn, resample=Image.BICUBIC, fillcolor=BG)
        mask = Image.new("L", face.size, 0)
        ImageDraw.Draw(mask).ellipse((1, 1, face.size[0] - 2, face.size[1] - 2), fill=255)
        copy.paste(face, (fcx - r, fcy - r), mask)
    cd = ImageDraw.Draw(copy)
    cd.text((copy.size[0] // 2, 18), label, font=label_font, fill=TEXT, anchor="mm")
    cd.text((copy.size[0] // 2, copy.size[1] - 20), value, font=value_font, fill=ORANGE, anchor="mm")
    if not enabled:
        copy = Image.blend(copy, Image.new("RGB", copy.size, BG), 0.45)
    # Labels wider than the knob: give the copy a wider canvas.
    canvas = Image.new("RGB", (copy.size[0] + 80, copy.size[1]), BG)
    canvas.paste(copy, (40, 0))
    cdc = ImageDraw.Draw(canvas)
    cdc.rectangle((0, 0, canvas.size[0], 34), fill=BG)
    cdc.text((canvas.size[0] // 2, 18), label, font=label_font, fill=TEXT if enabled else (150, 150, 150), anchor="mm")
    im.paste(canvas, (px - 40, py))
    ny = py + copy.size[1] + 10
    for line in notes:
        d.text((px + copy.size[0] // 2, ny), line, font=note_font, fill=SECONDARY if enabled else (100, 100, 100), anchor="ma")
        ny += 28

# Row of four at the drawer's knob size, centres 150 px (1x) apart, starting under the tabs.
knob(40, 60, "Response", "0", 0, ["Lows (-) or highs (+)", "saturate first; quiet", "material keeps its tone."])
knob(190, 60, "Head bump", "0.0 dB", 150, ["Tape: the low bump", "of a tape machine,", "around 60 Hz."])
knob(340, 60, "Dynamic", "0 %", 150, ["Tube: the bias moves", "with the signal, so hits", "distort unlike sustains."], enabled=False)
knob(490, 60, "Drift", "0 %", 150, ["Every Type: Drive and", "bias wander slowly,", "as analog gear does."])

# The page's note, in the drawer's note style.
nx, ny = at(24, 270)
d.text((nx, ny), "Response, Head bump and Dynamic act on the mid band and the outer bands.", font=note_font, fill=SECONDARY)

im.save(OUT)
print("wrote", OUT)
