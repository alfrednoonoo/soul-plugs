# Phase 6 mockups 82 and 83: Soul Verb's Air (P6-VERB-S1, docs/phase6-design/verb.md, section 6).
# 82, on docs/images/verb-generators.png (2x): the Reverb Generator card grows by one 66 px column
#     (356 to 422 px) and Air takes row 1's new sixth place, beside Spread; the cards to its right
#     move along the rack, which scrolls as it does today. Air is drawn at 100 %, a new module's value.
# 83, on docs/images/verb.png (2x): a File module playing a library IR shows an "Air" checkbox beside
#     Mix to mono (card 152, 225). It's drawn with the default IR, Halls / Concert Hall.
# Run from the repo root: python design/phase6-mockup-src/verb_air_mockup.py
from PIL import Image, ImageDraw, ImageFont

S = 2
RACK_TOP = 273          # the cards' top in the window, 1x
RACK_RIGHT = 734        # where the rack meets the right-hand panel, 1x
TEXT = (255, 255, 255)
TEAL = (0, 169, 133)

label_font = ImageFont.truetype("assets/fonts/Inter-Regular.ttf", 26)
value_font = ImageFont.truetype("assets/fonts/Inter-Regular.ttf", 24)

def win(x, y):
    return (x * S, y * S)

# --- 82: the generator card with Air ----------------------------------------------------------
im = Image.open("docs/images/verb-generators.png").convert("RGB")
card_bg = im.getpixel(win(200, RACK_TOP + 230))
card_right = 356
extra = 66

CARD_BOTTOM = 624        # the cards' bottom in the window, 1x

# The card's close cross and its edge handle, copied before anything moves.
cross_box = (330, RACK_TOP + 6, 354, RACK_TOP + 30)
cross = im.crop(tuple(v * S for v in cross_box))
handle_box = (351, RACK_TOP + 160, 356, RACK_TOP + 190)
handle = im.crop(tuple(v * S for v in handle_box))

# Move what's right of the card along by one column, clipped at the rack's right edge.
moving = im.crop((card_right * S, RACK_TOP * S, RACK_RIGHT * S, CARD_BOTTOM * S))
im.paste(card_bg, (card_right * S, RACK_TOP * S, (card_right + extra) * S, CARD_BOTTOM * S))
im.paste(moving.crop((0, 0, (RACK_RIGHT - card_right - extra) * S, moving.size[1])), ((card_right + extra) * S, RACK_TOP * S))

# The cross and the handle move to the card's new right edge.
im.paste(card_bg, tuple(v * S for v in cross_box))
im.paste(cross, ((cross_box[0] + extra) * S, cross_box[1] * S))
im.paste(card_bg, tuple(v * S for v in handle_box))
im.paste(handle, ((handle_box[0] + extra) * S, handle_box[1] * S))

# Air: a copy of Spread's slot (12 + 66 x 4, 56, 66, 99), relabelled.
sx, sy = 12 + 66 * 4, RACK_TOP + 56
slot = im.crop((sx * S, sy * S, (sx + 66) * S, (sy + 99) * S))
d = ImageDraw.Draw(slot)
d.rectangle((0, 0, slot.size[0], 34), fill=card_bg)
d.rectangle((0, slot.size[1] - 40, slot.size[0], slot.size[1]), fill=card_bg)
d.text((slot.size[0] // 2, 19), "Air", font=label_font, fill=TEXT, anchor="mm")
d.text((slot.size[0] // 2, slot.size[1] - 21), "100 %", font=value_font, fill=TEAL, anchor="mm")
im.paste(slot, ((12 + 66 * 5) * S, sy * S))

im.save("reference/phase6/82__verb_p6_air_generator_mockup.png")
print("wrote reference/phase6/82__verb_p6_air_generator_mockup.png")

# --- 83: a library IR's File card with Air ------------------------------------------------------
im = Image.open("docs/images/verb.png").convert("RGB")
fbg = im.getpixel(win(200, RACK_TOP + 200))
dd_bg = im.getpixel(win(200, RACK_TOP + 104 + 4))
d = ImageDraw.Draw(im)
crumb_font = ImageFont.truetype("assets/fonts/Inter-Medium.ttf", 24)
name_font = ImageFont.truetype("assets/fonts/Inter-Medium.ttf", 30)

# Breadcrumb and file name: the library's.
d.rectangle((*win(24, RACK_TOP + 68), *win(272, RACK_TOP + 88)), fill=fbg)
d.text(win(24, RACK_TOP + 78), "/ Library / Halls", font=crumb_font, fill=(126, 126, 126), anchor="lm")
d.rectangle((*win(30, RACK_TOP + 108), *win(240, RACK_TOP + 132)), fill=dd_bg)
d.text(win(34, RACK_TOP + 120), "Concert Hall", font=name_font, fill=TEXT, anchor="lm")

# The Air checkbox beside Mix to mono: the same checked box, then its label.
box = im.crop((*win(24, RACK_TOP + 225), *win(39, RACK_TOP + 243)))
im.paste(box, win(152, RACK_TOP + 225))
d.text(win(162 + 8, RACK_TOP + 234), "Air", font=ImageFont.truetype("assets/fonts/Inter-Regular.ttf", 28), fill=TEXT, anchor="lm")

im.save("reference/phase6/83__verb_p6_air_library_mockup.png")
print("wrote reference/phase6/83__verb_p6_air_library_mockup.png")
