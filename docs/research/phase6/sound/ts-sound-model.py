# Soul TS sound model (Phase 6 round 2, docs/research/phase6/sound/ts.md).
# A line-by-line port of TsDsp::gainDbFor (plugins/ts/src/TsDsp.cpp:161-209) with Link on, at
# 48 kHz, TS's defaults (Speed 8 ms, Length 180 ms, Sensitivity 60 %, Dead band 1 dB, Medium),
# optionally with round 1's P6-TS-1 (a 25 ms hold on the level envelope).
# 1. How fast the gain moves at a hit: samples from 10 % to 90 % of the attack boost.
# 2. Bass under a kick (a 70 Hz bass note held through the hit), Attack +12 dB, Lookahead off:
#    energy above 2 kHz added by the gain's edge, against a bass with no kick (dB re the bass),
#    for the gain as built and the gain's rise smoothed by a one-pole of 0.3 and 1 ms.
#    And what the smoothing costs: the kick click's level after shaping.
# 3. Negative Sustain on a ringing tom: does the output level rise again as the window closes?
# 4. Attack boost focused above a frequency: out = x + (g - 1) * HP(x), the nvelope / Envolution
#    idea; bass THD and the kick's click.
import math
import numpy as np

fs = 48000.0


def coef(ms):
    return 1.0 - math.exp(-1.0 / max(1e-9, ms * 1e-3 * fs))


def gains(x, attack_db=0.0, sustain_db=0.0, speed=8.0, length=180.0, sens=0.6, dead=1.0, contour="medium", hold_ms=0.0, limited=False, held_cut=False):
    env_rel, fa, fr, sa, sr = coef(10.0), coef(0.1), coef(20.0), coef(speed), coef(20.0)
    peak_fall = 6.0 / fs
    L = max(1.0, length * 1e-3 * fs)
    span = 12.0 - 9.0 * sens
    hold = int(round(hold_ms * 1e-3 * fs))
    env = 0.0; cut = 0.0; fast = slow = peak = last_fast = -200.0; since = 0; held_left = 0
    g = np.zeros(len(x))
    for i, v in enumerate(np.abs(x)):
        if v > env:
            env = v; held_left = hold
        elif held_left > 0:
            held_left -= 1
        else:
            env += (v - env) * env_rel
        level = 20 * math.log10(max(env, 1e-10))
        fast += (fa if level > fast else fr) * (level - fast)
        slow += (sa if level > slow else sr) * (level - slow)
        peak = max(level, peak - peak_fall)
        floor = min(max((level + 90.0) / 10.0, 0.0), 1.0)
        a = min(max((fast - slow - dead) / span, 0.0), 1.0) * floor
        since = 0 if a > 0 else since + 1
        u = min(1.0, since / L)
        s = 0.0
        if u < 1.0 and sustain_db != 0.0:
            w = math.exp(-5 * u) * (1 - u) if contour == "sharp" else (0.5 + 0.5 * math.cos(math.pi * u) if contour == "smooth" else 1 - u)
            s = min(max((peak - fast - dead) / span, 0.0), 1.0) * w * floor
        if held_cut and sustain_db < 0.0:
            # Candidate B: a cut grows as the sound decays and is held to the next hit (no window).
            raw = min(max((peak - fast - dead) / span, 0.0), 1.0) * floor
            cut = raw if since == 0 else max(cut, raw)
            s = cut
        g[i] = attack_db * a + sustain_db * s
        if limited and sustain_db < 0.0 and i > 0 and since > 0:
            # Candidate: a cut may let go no faster than the level is falling, so the output
            # never rises between hits (the gain's rise per sample <= the fast follower's fall).
            fall = max(0.0, last_fast - fast)
            g[i] = min(g[i], g[i - 1] + fall)
        last_fast = fast
    return g


def smooth_rise(gdb, ms):
    # One-pole on the gain in dB, rising only (falls pass as built).
    c = coef(ms); y = np.empty_like(gdb); v = 0.0
    for i, t in enumerate(gdb):
        v = v + (t - v) * c if t > v else t
        y[i] = v
    return y


def kick(n, at, level=0.5):
    t = np.arange(n) / fs - at / fs
    x = np.zeros(n)
    on = t >= 0
    tt = t[on]
    body = np.sin(2 * np.pi * (55 * tt + 60 * 0.03 * (1 - np.exp(-tt / 0.03)))) * np.exp(-tt / 0.12)
    rng = np.random.default_rng(3)
    click = rng.standard_normal(len(tt)) * np.exp(-tt / 0.0015) * 0.6
    x[on] = level * (body + click)
    return x, click


def hp1(x, f, order=1):
    # Butterworth high-pass, bilinear: 1st order (a 6 dB/oct tilt) or 2nd (as the detector SVF).
    w = math.tan(math.pi * f / fs)
    if order == 1:
        b = [1 / (1 + w), -1 / (1 + w), 0.0]; a = [(w - 1) / (1 + w), 0.0]
    else:
        k = math.sqrt(2); a0 = 1 + k * w + w * w
        b = [1 / a0, -2 / a0, 1 / a0]; a = [2 * (w * w - 1) / a0, (1 - k * w + w * w) / a0]
    y = np.zeros(len(x)); x1 = x2 = y1 = y2 = 0.0
    for i, v in enumerate(x):
        o = b[0] * v + b[1] * x1 + b[2] * x2 - a[0] * y1 - a[1] * y2
        x2, x1, y2, y1 = x1, v, y1, o; y[i] = o
    return y


def band_energy(y, lo, start, stop):
    seg = y[start:stop] * np.hanning(stop - start)
    Y = np.abs(np.fft.rfft(seg, 1 << 16)) ** 2
    f = np.fft.rfftfreq(1 << 16, 1 / fs)
    return Y[f > lo].sum()


n = int(0.6 * fs); at = int(0.1 * fs)
k, _ = kick(n, at)
t = np.arange(n) / fs
bass = 0.3 * np.sin(2 * np.pi * 70 * t)

print("1. Gain edge at a kick, Attack +12 dB, defaults: samples from 10 % to 90 % of the boost")
g = gains(k + bass, attack_db=12.0)
gmax = g[at:].max(); i10 = at + np.argmax(g[at:] >= 0.1 * gmax); i90 = at + np.argmax(g[at:] >= 0.9 * gmax)
print(f"   peak boost {gmax:.1f} dB, rise {i90 - i10} samples ({(i90 - i10) / fs * 1e3:.3f} ms), starting {(i10 - at) / fs * 1e3:.3f} ms after the hit")

print("\n2. Bass under the kick: energy above 2 kHz from the bass's share, 0-30 ms after the hit, re the bass")
win = (at - int(0.002 * fs), at + int(0.030 * fs))
ref = band_energy(bass, 0, *win)
for name, gg in [("as built", g), ("rise 0.3 ms", smooth_rise(g, 0.3)), ("rise 1 ms", smooth_rise(g, 1.0))]:
    lin = 10 ** (gg / 20)
    # The bass's share of the output: the gain applied to the bass alone (the kick's own HF is wanted).
    hf = band_energy(bass * lin, 2000, *win)
    clickdb = 10 * math.log10(band_energy(k * lin, 2000, at, at + int(0.005 * fs)) / band_energy(k, 2000, at, at + int(0.005 * fs)))
    print(f"   {name:12s} bass HF {10*math.log10(hf/ref):7.1f} dB   kick click (>2 kHz, first 5 ms) {clickdb:+5.1f} dB")

print("\n3. A tom ringing (110 Hz, 60 dB in 0.8 s), Sustain -12 dB: output level re the hit at 50-400 ms")
tom = np.zeros(n); tt = t[at:] - t[at]
tom[at:] = 0.5 * np.sin(2 * np.pi * 110 * tt) * 10 ** (-60 * tt / 0.8 / 20)
for length, lim, hc in ((180.0, False, False), (60.0, False, False), (180.0, True, False), (60.0, True, False), (180.0, False, True)):
    gs = gains(tom, sustain_db=-12.0, length=length, limited=lim, held_cut=hc)
    if lim and length == 180.0:
        print("   candidate A (a cut lets go no faster than the level falls):")
    if hc:
        print("   candidate B (the cut held to the next hit; Length unused):")
    row = []
    for ms in (20, 50, 100, 150, 200, 300, 400):
        j = at + int(ms * 1e-3 * fs)
        lvl = -60 * ms / 800 + gs[j]
        row.append(lvl)
    rises = max(row[i + 1] - row[i] for i in range(len(row) - 1))
    print(f"   Length {length:4.0f} ms: " + " ".join(f"{v:6.1f}" for v in row) + f"   largest rise between points {rises:+.1f} dB")
    # Finest: the output envelope's largest rise over any 20 ms.
    env = (-60 * (t[at:] - t[at]) / 0.8 + gs[at:])[int(0.03 * fs):]
    step = int(0.02 * fs)
    print(f"      from 30 ms on, the envelope's largest change over 20 ms: {np.max(env[step:] - env[:-step]):+.2f} dB "
          f"(the tom alone: -1.50 dB)")

print("\n4. Attack boost focused above 150 Hz: out = x + (g - 1) * HP(x); energy in the hit re no shaping")
lin = 10 ** (g / 20)
src = k + bass
lowref = band_energy(src, 0, *win) - band_energy(src, 150, *win)
hiref = band_energy(src, 2000, at, at + int(0.005 * fs))
for name, y in [("full range", src * lin), ("1st-order focus", src + (lin - 1) * hp1(src, 150.0, 1)),
                ("2nd-order focus", src + (lin - 1) * hp1(src, 150.0, 2))]:
    low = band_energy(y, 0, *win) - band_energy(y, 150, *win)
    print(f"   {name:16s} under 150 Hz {10*math.log10(low/lowref):+5.1f} dB, over 2 kHz {10*math.log10(band_energy(y,2000,at,at+int(0.005*fs))/hiref):+5.1f} dB")
# The bass note's share under four hits 120 ms apart: energy over 200 Hz against the 70 Hz note.
hits = np.zeros(n)
for j in range(4):
    kk, _ = kick(n, at + j * int(0.12 * fs), 0.25)
    hits += kk
gl = 10 ** (gains(hits + bass, attack_db=12.0) / 20)
for name, yb in [("full range", bass * gl), ("1st-order focus", bass + (gl - 1) * hp1(bass, 150.0, 1))]:
    m = int(0.48 * fs)
    seg = yb[at:at + m] * np.hanning(m)
    Y = np.abs(np.fft.rfft(seg, 1 << 16)) ** 2
    f = np.fft.rfftfreq(1 << 16, 1 / fs)
    print(f"   bass under four hits, {name:16s}: over 200 Hz re the note {10*math.log10(Y[f > 200].sum() / Y[(f > 60) & (f < 80)].sum()):6.1f} dB")

print("\n5. Round 1's P6-TS-1 hold (25 ms) does not change the kick: peak boost and rise")
gh = gains(k + bass, attack_db=12.0, hold_ms=25.0)
print(f"   hold 25 ms: peak {gh.max():.1f} dB, boost at +10 ms {gh[at + 480]:.2f} dB (built {g[at + 480]:.2f})")
