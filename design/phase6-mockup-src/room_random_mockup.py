# Phase 6 mockup 84: Soul Room's EDIT drawer with P6-ROOM-5's "Random mod" checkbox under Mod rate
# (docs/phase6-design/room.md, section 4). Drawn on the v1.7.5 screenshot docs/images/room-edit.png (2x).
# The drawer's own coordinates (RoomEditor.cpp) are the window's less 79 px in y; the checkbox goes at
# drawer (530, 226, 110, 20), in the empty space between Mod rate's value and Auto gain.
# Run from the repo root: python design/phase6-mockup-src/room_random_mockup.py
from PIL import Image, ImageDraw, ImageFont

S = 2
DRAWER_Y = 79

def at(x, y):
    return (x * S, (y + DRAWER_Y) * S)

im = Image.open("docs/images/room-edit.png").convert("RGB")
d = ImageDraw.Draw(im)

# The unchecked box of "Gate the tail" (drawer 26, 284), then the label in the drawer's checkbox style.
bx, by = at(26, 284)
box = im.crop((bx, by, bx + 16 * S, by + 20 * S))
im.paste(box, at(530, 226))
font = ImageFont.truetype("assets/fonts/Inter-Regular.ttf", 28)
tx, ty = at(530 + 22, 236)
d.text((tx, ty), "Random mod", font=font, fill=(255, 255, 255), anchor="lm")

im.save("reference/phase6/84__room_p6_random_mod_mockup.png")
print("wrote reference/phase6/84__room_p6_random_mod_mockup.png")
