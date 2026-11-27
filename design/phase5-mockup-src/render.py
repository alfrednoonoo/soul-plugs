"""Renders the Phase 5 mockup (harmony.html) to reference/phase5/ at 2x.

    python design/phase5-mockup-src/render.py
"""
import pathlib
import subprocess

from PIL import Image

ROOT = pathlib.Path(__file__).resolve().parents[2]
SRC = ROOT / "design" / "phase5-mockup-src"
OUT = ROOT / "reference" / "phase5"
EDGE = r"C:\Program Files (x86)\Microsoft\Edge\Application\msedge.exe"

OUT.mkdir(exist_ok=True)
for name, number in (("harmony", 78),):
    png = OUT / f"{number}__{name}_mockup.png"
    subprocess.run([EDGE, "--headless=new", "--disable-gpu", "--hide-scrollbars", "--force-device-scale-factor=2",
                    "--window-size=820,1700", f"--screenshot={png}", (SRC / f"{name}.html").as_uri()], capture_output=True)
    image = Image.open(png).convert("RGB")
    pixels = image.load()
    bottom = image.height - 1
    while bottom > 0 and all(pixels[x, bottom] == (18, 18, 18) for x in range(0, image.width, 7)):
        bottom -= 1
    image.crop((0, 0, image.width, min(image.height, bottom + 40))).save(png)
    print("wrote", png.relative_to(ROOT))
