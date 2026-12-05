# Soul DS-Mini sound model (Phase 6 round 2, docs/research/phase6/sound/ds-mini.md).
# DS-Mini is Soul DS's engine behind one knob (plugins/dsmini/src/DsMiniProcessor.cpp:96-104):
# Threshold = -4 x Amount dB relative, Range = -1.8 x Amount dB (Hiss: -56 + 4 x Amount dBFS absolute).
# This reuses ds-sound-model.py's port of the engine and the DS tests' synthetic voice.
# 1. Amount 2, 5 (default) and 8 on the Female voice (7 kHz, 1.4 oct) and Male voice (5 kHz,
#    1 oct) profiles: the "s" bursts' cut and the vowels' 4-9 kHz loss, and how much of the
#    vowels' time is cut by more than 1 dB, as built and with P6-DS-S1 (band RMS over 5 ms), whose
#    level reads lower, so Threshold = -slope x Amount + lift: today's 4 dB a step lifted by 8 or
#    12 dB, 2 dB a step lifted by 4 dB, and Range doing most of the work: 1 dB a step from -8 dB
#    and 1.5 dB a step from -5 dB.
# 2. The Sibilance and Hiss profiles' shelf (5 kHz) at Amount 3, 5 and 7, as built and with S2.
import math
import os

import numpy as np

here = os.path.dirname(os.path.abspath(__file__))
src = open(os.path.join(here, "ds-sound-model.py"), encoding="utf-8").read()
ns = {}
exec(src.split("\ndef thr_for_cut")[0], ns)          # the engine port and the test voice
shelf_src = src[src.index("def shelf_response"):src.index("F = [2000")]
exec(shelf_src, ns)

de_ess, seg_db, hf, fs = ns["de_ess"], ns["seg_db"], ns["hf"], ns["fs"]
x, ends, period, blen = ns["x"], ns["ends"], ns["period"], ns["blen"]
x = x[:int(2.5 * fs)]
ends = [e for e in ends if e <= len(x)]
vowels = [(e + int(0.05 * fs), e + period - blen) for e in ends[:-1]]
bursts = [(e - blen, e) for e in ends]

profiles = {"Female voice": dict(freq=7000.0, width=1.4), "Male voice": dict(freq=5000.0, width=1.0)}

print("\n1. Amount on the test voice: 's' cut / vowels' 4-9 kHz / share of vowel time cut over 1 dB")
for pname, pk in profiles.items():
    print(pname)
    variants = [("as built", dict(), 4.0, 0.0)] + [("S1, %g dB/step %+g" % (k, lift), dict(detector="rms"), k, lift)
                                                 for k, lift in ((4.0, 8.0), (4.0, 12.0), (2.0, 4.0), (1.0, -8.0), (1.5, -5.0))]
    for vname, kw, slope, lift in variants:
        row = []
        for amount in (2.0, 5.0, 8.0):
            y, r = de_ess(x, threshold=-slope * amount + lift, rng_db=-1.8 * amount, **pk, **kw)
            vr = np.concatenate([r[a:b] for a, b in vowels])
            row.append("%5.1f / %5.2f / %3.0f %%" % (seg_db(x, y, bursts, hf), seg_db(x, y, vowels, hf), 100.0 * np.mean(vr > 1.0)))
        print("  %-22s Amount 2: %s | 5: %s | 8: %s" % (vname, *row))

print("\n2. Sibilance and Hiss profiles: the shelf at 5 kHz, dB")
F = [2000, 3000, 4000, 5000, 6000, 8000, 10000, 16000]
print("  %-26s" % "Hz" + " ".join("%6d" % f for f in F))
for amount in (3.0, 5.0, 7.0):
    g = 10 ** (-1.8 * amount / 20)
    for proper in (False, True):
        print("  %-26s" % ("Amount %d (%.1f dB), %s" % (amount, -1.8 * amount, "S2" if proper else "as built"))
              + " ".join("%6.1f" % v for v in ns["shelf_response"](5000.0, g, F, proper)))
