# Soul Exciter design model (docs/phase6-design/exciter.md). Run: python exciter-model.py
# Part 1: P6-EXCITER-S1's top end: today the linear part also passes the 0.45 fs low-pass (and, at
#         Off, ADAA's half sample); in S1 it passes only the pre high-pass.
# Part 2: S1's split. The ADAA curve output equals the ADAA of the identity (the two-sample average)
#         plus the ADAA of h(x) = shape(x) - x, to rounding.
# Part 3: P6-EXCITER-S2, Density: the side chain scaled by k = (ref / env)^Density before the curve and
#         by 1 / k after it; ref -12 dBFS peak (the THD read-out's tone), floor -50 dBFS. Harmonics
#         against the dry for steady tones at Density 0, 50 and 100 %.
# Part 4: the envelope's attack. A hit after near-silence: with a 1 ms attack, k is still large when the
#         hit arrives, the curve reaches its limit, and h(x) = shape(x) - x is about -x: the "harmonics"
#         become an inverted copy of the signal. With an instant attack (peak hold), k * |u| never
#         passes ref * Clip Boost on the base-rate samples.
import numpy as np

SQ2 = np.sqrt(2.0)
LIMIT = 1.5

def shape(x):
    return np.where(np.abs(x) >= LIMIT, np.sign(x), x - 4 / 27 * x ** 3)

def anti(x):
    m = np.abs(x)
    return np.where(m >= LIMIT, m - 0.5625, 0.5 * x * x - x ** 4 / 27)

def db(x):
    return 20 * np.log10(np.abs(x) + 1e-300)

def hp2_s(f, F):
    s = 1j * f / F
    return s * s / (s * s + SQ2 * s + 1)

def lp2_z(f, F, fs):
    # bilinear Butterworth low-pass, as JUCE's
    w = np.tan(np.pi * F / fs); z = np.exp(1j * 2 * np.pi * f / fs)
    n = 1 / (1 + SQ2 * w + w * w)
    b = np.array([w * w * n, 2 * w * w * n, w * w * n]); a1 = 2 * (w * w - 1) * n; a2 = (1 - SQ2 * w + w * w) * n
    return (b[0] + b[1] / z + b[2] / z ** 2) / (1 + a1 / z + a2 / z ** 2)

def part1():
    print("Part 1. Top end, low level: dry + linear part (dB) at 48 kHz, Drum Snap (Freq 2k, Clip Boost 9, Harmonics 50, Mix Back -6)")
    fs = 48000.0
    g = 10 ** (9 / 20) * 0.5 * 10 ** (-6 / 20)
    for f in (10000, 16000, 18000, 20000):
        today4 = db(1 + g * hp2_s(f, 2000) ** 2 * lp2_z(f, 0.45 * fs, fs))
        todayoff = db(1 + g * hp2_s(f, 2000) ** 2 * lp2_z(f, 0.45 * fs, fs) * np.exp(-1j * np.pi * f / fs))
        s1 = db(1 + g * hp2_s(f, 2000))
        print(f"  {f:5d} Hz: today 4x {today4:+.2f}, today Off {todayoff:+.2f}, S1 (any factor) {s1:+.2f}")

def part2():
    print("\nPart 2. The split: ADAA(shape) against ADAA(identity) + ADAA(h), h = shape - x, antiderivative anti - x^2/2")
    rng = np.random.default_rng(1)
    x = np.cumsum(rng.standard_normal(20000)) * 0.02 + 0.375
    prev, cur = x[:-1], x[1:]
    d = cur - prev
    full = np.where(np.abs(d) < 1e-6, shape(0.5 * (cur + prev)), (anti(cur) - anti(prev)) / np.where(d == 0, 1, d))
    ha = lambda v: anti(v) - 0.5 * v * v
    split = 0.5 * (cur + prev) + np.where(np.abs(d) < 1e-6, shape(0.5 * (cur + prev)) - 0.5 * (cur + prev),
                                          (ha(cur) - ha(prev)) / np.where(d == 0, 1, d))
    print(f"  largest difference over 20000 samples reaching +-{np.max(np.abs(x)):.1f}: {np.max(np.abs(full - split)):.2e}")

FS = 192000.0

def bq_hp(x, F):
    w = np.tan(np.pi * F / FS); n = 1 / (1 + SQ2 * w + w * w)
    b0, b1, b2 = n, -2 * n, n; a1 = 2 * (w * w - 1) * n; a2 = (1 - SQ2 * w + w * w) * n
    y = np.zeros_like(x); x1 = x2 = y1 = y2 = 0.0
    for i, v in enumerate(x):
        o = b0 * v + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2
        x2, x1, y2, y1 = x1, v, y1, o; y[i] = o
    return y

def envelope(high, attack_ms, release_ms, floor):
    a = 1.0 if attack_ms == 0 else 1 - np.exp(-1 / (attack_ms * 1e-3 * FS))
    r = 1 - np.exp(-1 / (release_ms * 1e-3 * FS))
    e = floor; out = np.empty_like(high)
    for i, v in enumerate(np.abs(high)):
        e += (a if v > e else r) * (v - e)
        e = max(e, floor); out[i] = e
    return out

def h(u, bias):
    return shape(u + bias) - shape(np.array(bias)) - u

def amp(y, f, a=None, b=None):
    s = y[a:b] if a is not None else y[len(y) // 2:]
    t = np.arange(len(s)) / FS; w = np.hanning(len(s))
    return abs(np.sum(s * w * np.exp(-2j * np.pi * f * t))) * 2 / np.sum(w)

REF = 10 ** (-12 / 20); FLOOR = 10 ** (-50 / 20)
F, F0 = 2000.0, 4000.0
BOOST = 10 ** (9 / 20); BIAS = 0.375

def harmonics_out(x, density, attack_ms=0.0):
    high = bq_hp(x, F)
    env = envelope(high, attack_ms, 40.0, FLOOR)
    k = (REF / env) ** density
    u = high * BOOST
    return bq_hp(h(u * k, BIAS) / k, F), u

def part3():
    print("\nPart 3. Density: harmonics (2nd to 5th) against the dry tone (dB), 4 kHz, Freq 2 kHz, Clip Boost 9 dB, Character 50 %")
    t = np.arange(int(FS * 0.06)) / FS
    for lvl in (-60, -50, -40, -30, -18, -12, -6):
        x = 10 ** (lvl / 20) * np.sin(2 * np.pi * F0 * t)
        cells = []
        for dens in (0.0, 0.5, 1.0):
            y, _ = harmonics_out(x, dens)
            hs = np.sqrt(sum(amp(y, k * F0) ** 2 for k in (2, 3, 4, 5)))
            cells.append(f"{dens * 100:3.0f} % {db(hs / amp(x, F0)):6.1f}")
        print(f"  {lvl:4d} dBFS peak: " + " | ".join(cells))

def part4():
    print("\nPart 4. A hit after near-silence: 4 kHz at -12 dBFS peak from t = 5 ms, after white noise at -70 dBFS RMS.")
    print("  Density 100 %. The harmonic term's component at the tone's own frequency, against the dry tone (dB):")
    print("  over 0-2 ms of the hit, and 20-30 ms. Near 0 dB means h is cancelling the tone (h = -u at the curve's limit).")
    n = int(FS * 0.04); t = np.arange(n) / FS
    rng = np.random.default_rng(2)
    x = rng.standard_normal(n) * 10 ** (-70 / 20)
    on = int(FS * 0.005)
    x[on:] += REF * np.sin(2 * np.pi * F0 * (t[on:] - t[on]))
    for attack in (1.0, 0.0):
        y, u = harmonics_out(x, 1.0, attack)
        dry = REF / 2  # the hanning-weighted amplitude of the tone over a whole window is REF; amp() gives it
        a0 = amp(y, F0, on, on + int(FS * 0.002)); a1 = amp(y, F0, on + int(FS * 0.02), on + int(FS * 0.03))
        d0 = amp(x, F0, on, on + int(FS * 0.002)); d1 = amp(x, F0, on + int(FS * 0.02), on + int(FS * 0.03))
        label = "1 ms attack" if attack else "instant attack"
        print(f"  {label:15s}: 0-2 ms {db(a0 / d0):6.1f} dB | 20-30 ms {db(a1 / d1):6.1f} dB")

if __name__ == "__main__":
    part1(); part2(); part3(); part4()
