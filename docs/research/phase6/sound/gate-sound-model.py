# Soul Gate sound model (Phase 6 round 2, docs/research/phase6/sound/gate.md).
# The gain curve as GateDsp::gainFor builds it (plugins/gate/src/GateDsp.cpp): the machine's
# position p moves linearly over Attack or Release, shaped = 0.5 - 0.5 cos(pi p), and the gain in dB
# is Range x (1 - shaped). A Range at or below -80 dB counts as -inf and its curve runs to -120 dB
# (GateDsp.h:27-28). Noise is multiplied by `shaped` (the open amount), not by the gain.
# 1. How long the curve takes to reach -6, -20, -40 and -60 dB, by Range (Release 100 ms).
# 2. The same for the opening (Attack 0.5 ms, the minimum, and 5 ms).
# 3. The click when the gate opens on a bass tone: energy above 1 kHz, by curve.
# 4. Noise against the gated audio during the release.
# Candidate "floor80": a -inf Range uses the -80 dB curve with its floor subtracted, so it still
# reaches exact 0: g = (10^(-80(1-s)/20) - 10^(-4)(1-s)) / (1 - 0)  (s = shaped).
import math
import numpy as np

fs = 48000.0


def shaped(p):
    return 0.5 - 0.5 * np.cos(np.pi * np.clip(p, 0.0, 1.0))


def gain_ours(s, range_db):
    span = -120.0 if range_db <= -80.0 else range_db
    return 10.0 ** (span * (1.0 - s) / 20.0)


def gain_floor80(s, range_db):
    if range_db > -80.0:
        return gain_ours(s, range_db)
    return 10.0 ** (-80.0 * (1.0 - s) / 20.0) - 1.0e-4 * (1.0 - s)


def gain_rate(t_ms, range_db, ms_per_40db):
    # SSL-style: a fixed rate in dB per ms, linear in dB, so a deeper Range takes longer.
    span = 120.0 if range_db <= -80.0 else -range_db
    return 10.0 ** (-np.maximum(0.0, span - t_ms * 40.0 / ms_per_40db) / 20.0)


def times_to(levels_db, curve, length_ms, closing):
    n = int(round(length_ms * 1e-3 * fs))
    t = np.arange(n + 1) / fs * 1e3
    p = 1.0 - np.arange(n + 1) / n if closing else np.arange(n + 1) / n
    g = curve(shaped(p))
    db = 20 * np.log10(np.maximum(g, 1e-30))
    out = []
    for L in levels_db:
        idx = np.nonzero(db <= L)[0] if closing else np.nonzero(db >= L)[0]
        out.append(t[idx[0]] if len(idx) else float("nan"))
    return out


print("1. Release 100 ms: ms from the start of the release to each level")
print("   Range       -6 dB  -20 dB  -40 dB  -60 dB")
for r in [-20.0, -40.0, -60.0, -79.0, -200.0]:
    name = "-inf" if r <= -80 else f"{r:.0f}"
    a = times_to([-6, -20, -40, -60], lambda s: gain_ours(s, r), 100.0, True)
    print(f"   {name:>5} ours " + " ".join(f"{x:6.1f}" for x in a))
    if r <= -80:
        b = times_to([-6, -20, -40, -60], lambda s: gain_floor80(s, r), 100.0, True)
        print(f"   {name:>5} fl80 " + " ".join(f"{x:6.1f}" for x in b))

print("\n2. Opening: ms from the start of the attack to each level")
for att in [0.5, 5.0]:
    print(f"   Attack {att} ms   -40 dB  -20 dB  -6 dB  -1 dB")
    for r in [-40.0, -79.0, -200.0]:
        name = "-inf" if r <= -80 else f"{r:.0f}"
        a = times_to([-40, -20, -6, -1], lambda s: gain_ours(s, r), att, False)
        print(f"   {name:>5} ours       " + " ".join(f"{x:6.2f}" for x in a))
        if r <= -80:
            b = times_to([-40, -20, -6, -1], lambda s: gain_floor80(s, r), att, False)
            print(f"   {name:>5} floor80    " + " ".join(f"{x:6.2f}" for x in b))
            c = times_to([-40, -20, -6, -1], lambda s: s, att, False)
            print(f"   {name:>5} lin. gain  " + " ".join(f"{x:6.2f}" for x in c))


def opening_click(curve, att_ms, f0=60.0, phase=0.5 * math.pi):
    # A steady tone, gate shut, then opened at t = 50 ms. Energy of the output above 1 kHz in the
    # 30 ms after the opening, against the tone's own energy in that window (dB).
    n = int(0.2 * fs)
    t = np.arange(n) / fs
    start = int(0.05 * fs)
    x = np.sin(2 * np.pi * f0 * (t - start / fs) + phase)
    na = max(1, int(round(att_ms * 1e-3 * fs)))
    p = np.clip((np.arange(n) - start) / na, 0.0, 1.0)
    p[: start] = 0.0
    g = curve(shaped(p))
    y = x * g
    seg = slice(start - int(0.005 * fs), start + int(0.030 * fs))
    Y = np.fft.rfft(y[seg] * np.hanning(len(y[seg])), 1 << 16)
    f = np.fft.rfftfreq(1 << 16, 1 / fs)
    P = np.abs(Y) ** 2
    return 10 * np.log10(P[f > 1000].sum() / P.sum())


print("\n3. Opening on a 60 Hz tone at its peak: energy above 1 kHz in the 30 ms after, re the total")
for att in [0.5, 2.0]:
    row = [opening_click(lambda s: gain_ours(s, -200.0), att),
           opening_click(lambda s: gain_ours(s, -79.0), att),
           opening_click(lambda s: gain_floor80(s, -200.0), att),
           opening_click(lambda s: s, att)]
    print(f"   Attack {att} ms: -inf ours {row[0]:6.1f}  -79 {row[1]:6.1f}  -inf floor80 {row[2]:6.1f}  linear-gain cosine {row[3]:6.1f} dB")

print("\n4. Release 100 ms, Range -inf: ms until each falls 20 dB / 40 dB")
a20, a40 = times_to([-20, -40], lambda s: gain_ours(s, -200.0), 100.0, True)
n20, n40 = times_to([-20, -40], lambda s: s, 100.0, True)
print(f"   gated audio {a20:5.1f} / {a40:5.1f}   Noise (x open amount) {n20:5.1f} / {n40:5.1f}")
# Noise against the audio half-way through the release (dB).
s_mid = shaped(np.array([0.5]))[0]
print(f"   half-way: audio {20*math.log10(gain_ours(s_mid, -200.0)):6.1f} dB, Noise {20*math.log10(s_mid):6.1f} dB")

print("\n5. A tom: 100 Hz, decaying 60 dB in 600 ms, gate closes when it is 30 dB down (Hold 0, Release 100 ms)")
for name, curve in [("-inf ours", lambda s: gain_ours(s, -200.0)), ("-79 ours", lambda s: gain_ours(s, -79.0)),
                    ("-inf floor80", lambda s: gain_floor80(s, -200.0))]:
    # The output's level (dB re the hit) 20, 50 and 100 ms into the release.
    vals = []
    for ms in (20.0, 50.0, 100.0):
        p = 1.0 - ms / 100.0
        vals.append(-30.0 - 60.0 * ms / 600.0 + 20 * math.log10(max(curve(shaped(np.array([p])))[0], 1e-30)))
    print(f"   {name:13s} " + "  ".join(f"{v:7.1f}" for v in vals) + "  dB")
