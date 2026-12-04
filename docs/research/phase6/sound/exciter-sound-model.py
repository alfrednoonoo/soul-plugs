# Soul Exciter sound model (Phase 6 round 2). Three questions:
#  1. What the linear part of the added path does to the tone: today it passes both
#     Butterworth high-passes at Freq (pre and post the shaper), so it sums with the dry in
#     antiphase near Freq. Compared with the linear part taking only the pre high-pass (S1).
#  2. How far the harmonics sit under that linear part, by level, Clip Boost and Character.
#  3. Today's static cubic against a level-normalised one (S2, "Density"): the harmonics'
#     level against the dry as the input level changes.
# Plus the Off case: today the linear part also passes ADAA's half-sample delay.
import numpy as np

SQ2 = np.sqrt(2.0)

def hp2(f, F):
    s = 1j * f / F
    return s * s / (s * s + SQ2 * s + 1)

def db(x):
    return 20 * np.log10(np.abs(x) + 1e-300)

def gain_of(boost_db, harmonics_pct, mixback_db):
    return 10 ** (boost_db / 20) * harmonics_pct / 100 * 10 ** (mixback_db / 20)

PRESETS = {  # ExciterProcessor.cpp:97-100, and two plain settings
    "Gentle Air": (6000, 3, 30, -9),
    "Vocal Presence": (3000, 6, 35, -9),
    "Drum Snap": (2000, 9, 50, -6),
    "Warm Top": (5000, 6, 40, -6),
    "Harmonics 50 %, rest default": (2000, 0, 50, -6),
    "Harmonics 100 %, Mix Back 0": (2000, 0, 100, 0),
}

print("1. Low-level response of dry + linear part (dB). today = HP2(F)^2; S1 = HP2(F) only")
for name, (F, cb, h, mb) in PRESETS.items():
    g = gain_of(cb, h, mb)
    ff = np.geomspace(F / 8, 20000, 4000)
    for label, H in (("today", hp2(ff, F) ** 2), ("S1", hp2(ff, F))):
        r = db(1 + g * H)
        i = np.argmin(r)
        at = lambda x, H2=label: db(1 + g * (hp2(x, F) ** 2 if H2 == "today" else hp2(x, F)))
        print(f"  {name:30s} {label:5s} dip {r[i]:+.2f} dB at {ff[i]:5.0f} Hz | at Freq {at(F):+.2f}"
              f" | 2F {at(2 * F):+.2f} | top {r[-1]:+.2f}")

print("\n   Off (no oversampling), 48 kHz: the linear part also carries ADAA's half sample")
fs = 48000.0
for name in ("Drum Snap", "Harmonics 100 %, Mix Back 0"):
    F, cb, h, mb = PRESETS[name]
    g = gain_of(cb, h, mb)
    for f in (10000, 15000, 18000, 20000):
        half = np.exp(-1j * np.pi * f / fs)  # half a sample
        today = db(1 + g * hp2(f, F) ** 2 * half)
        at4x = db(1 + g * hp2(f, F) ** 2)
        s1 = db(1 + g * hp2(f, F))
        print(f"  {name:30s} {f:5d} Hz: today Off {today:+.2f}, today 4x {at4x:+.2f}, S1 {s1:+.2f}")

# --- time-domain part, at 4x of 48 kHz ---------------------------------------------------
FS = 192000.0

def shape(x):
    return np.where(np.abs(x) >= 1.5, np.sign(x), x - 4 / 27 * x ** 3)

def bq_hp(x, F):
    w = np.tan(np.pi * F / FS); n = 1 / (1 + SQ2 * w + w * w)
    b0, b1, b2 = n, -2 * n, n; a1 = 2 * (w * w - 1) * n; a2 = (1 - SQ2 * w + w * w) * n
    y = np.zeros_like(x); x1 = x2 = y1 = y2 = 0.0
    for i, v in enumerate(x):
        o = b0 * v + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2
        x2, x1, y2, y1 = x1, v, y1, o; y[i] = o
    return y

def amp(y, f):
    n = len(y) // 2; s = y[n:]; t = np.arange(len(s)) / FS
    return abs(np.sum(s * np.exp(-2j * np.pi * f * t)) * 2 / len(s))

F, f0 = 2000.0, 4000.0
t = np.arange(int(FS * 0.05)) / FS

print("\n2. Tone at 4 kHz, Freq 2 kHz: all harmonics against the linear part of the added path (dB)")
for char in (0.5, 0.0, 1.0):
    bias = 0.75 * (1 - char)
    for cb in (0, 9, 24):
        cells = []
        for lvl in (-30, -18, -12, -6):
            x = 10 ** (lvl / 20) * np.sin(2 * np.pi * f0 * t)
            u = bq_hp(x, F) * 10 ** (cb / 20)
            y = bq_hp(shape(u + bias) - shape(np.array(bias)), F)
            lin = amp(y, f0); hs = np.sqrt(sum(amp(y, k * f0) ** 2 for k in (2, 3, 4, 5)))
            cells.append(f"{lvl} dBFS {db(hs / lin):6.1f}")
        print(f"  Character {char * 100:3.0f} %, Clip Boost {cb:2d} dB | " + " | ".join(cells))

print("\n3. Harmonics against the dry tone (dB), Character 50 %, Clip Boost 9 dB, Harmonics 50 %, Mix Back -6 dB")
print("   today: static cubic; S2: the side chain divided by its envelope before the curve and")
print("   multiplied back after it (envelope of a steady tone = its peak), target peak 0.7")
g_out = 0.5 * 10 ** (-6 / 20)
bias = 0.375
for lvl in (-40, -30, -18, -12, -6):
    x = 10 ** (lvl / 20) * np.sin(2 * np.pi * f0 * t)
    u = bq_hp(x, F) * 10 ** (9 / 20)
    today = bq_hp(shape(u + bias) - shape(np.array(bias)), F) * g_out
    env = max(np.max(np.abs(u[len(u) // 2:])), 1e-9)
    k = 0.7 / env
    s2 = bq_hp((shape(u * k + bias) - shape(np.array(bias))) / k, F) * g_out
    dry = amp(x, f0)
    row = []
    for label, y in (("today", today), ("S2", s2)):
        hs = np.sqrt(sum(amp(y, kk * f0) ** 2 for kk in (2, 3, 4, 5)))
        row.append(f"{label} {db(hs / dry):6.1f}")
    print(f"  {lvl:4d} dBFS: " + " | ".join(row))
