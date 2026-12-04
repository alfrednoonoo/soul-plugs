"""Soul Chorus sound model (Phase 6 round 2, docs/research/phase6/sound/chorus.md).

1. Age's saturation at the defaults: how much distortion the wet path gets, by input level and
   frequency, from the voices' sum (3 voices, 1/sqrt(3)) through Low cut and tanh(drive x)/drive.
2. Smooth random (Doubler, and the Smooth random shape): the pitch is the delay's slope, and the
   smoothstep between random points makes it zero at every point, once per cycle. Compared with a
   Catmull-Rom curve through the same points.
3. Spread: how much of one voice's pitch wobble the voices' sum keeps (3 voices, Classic).
4. Flange: how long the first notch spends in each octave, with the delay swept linearly (ours)
   or in log delay (an even sweep).
5. Hermite read: its high-frequency loss and how much it moves as the fraction sweeps.

Run: py -3 docs/research/phase6/sound/chorus-sound-model.py
"""
import math

import numpy as np

fs = 48000.0


def db(x):
    return 20 * np.log10(np.maximum(np.abs(x), 1e-30))


# ---------------------------------------------------------------- 1. Age's saturation
def tanh_pade(x):
    x2 = x * x
    y = x * (135135 + x2 * (17325 + x2 * (378 + x2))) / (135135 + x2 * (62370 + x2 * (3150 + x2 * 28)))
    return np.clip(y, -1, 1)


def svf_hp_gain(f, fc, q=0.7071):
    # second-order high-pass magnitude (the TPT SVF's analogue prototype, close enough at 150 Hz)
    s = 1j * f / fc
    return abs(s * s / (s * s + s / q + 1))


def wet_amplitude(f, voices=3, delay_ms=7.0, depth=0.45, spread=0.6, phase_deg=90.0):
    """Peak amplitude of the left wet channel for a unit sine, averaged over the LFO's cycle
    (static snapshots: the LFO moves slowly against the tone)."""
    sweep = min(depth * 5.0, 0.95 * delay_ms)
    amps = []
    for base in np.linspace(0, 1, 64, endpoint=False):
        left = 0j
        for v in range(voices):
            off = spread * v / voices
            pos = 0.0 if voices == 1 else -1 + 2 * v / (voices - 1)
            ph = base + off
            # Ensemble: sine plus 7 % at 6.7x
            lfo_l = math.sin(2 * math.pi * ph) + 0.07 * math.sin(2 * math.pi * (6.7 * ph + 0.37 * v))
            phr = ph + phase_deg / 360
            lfo_r = math.sin(2 * math.pi * phr) + 0.07 * math.sin(2 * math.pi * (6.7 * phr + 0.37 * v))
            yl = np.exp(-2j * math.pi * f * (delay_ms + sweep * lfo_l) * 1e-3)
            yr = np.exp(-2j * math.pi * f * (delay_ms + sweep * lfo_r) * 1e-3)
            m, s = 0.5 * (yl + yr), 0.5 * (yl - yr) * (1 - abs(pos))
            angle = (pos + 1) * 0.25 * math.pi
            pl = 1.0 if pos == 0 else math.cos(angle) * math.sqrt(2)
            left += pl * m + s
        amps.append(abs(left) / math.sqrt(voices))
    return float(np.mean(amps)), float(np.max(amps))


def thd_of_tanh(amplitude, drive):
    n = 4096
    t = np.arange(n) / n
    x = amplitude * np.sin(2 * math.pi * 8 * t)
    y = tanh_pade(drive * x) / drive
    spec = np.abs(np.fft.rfft(y))
    fund = spec[8]
    harm = math.sqrt(sum(spec[8 * k] ** 2 for k in range(2, 40)))
    return harm / fund, fund / (n / 2) / amplitude


print("1. Age at the defaults (Ensemble, 3 voices, Delay 7 ms, Depth 45 %, Age 25 %: drive 1.75)")
print("   tone      wet level against input   THD of the wet at input -18 / -12 / -6 dBFS   (Age 10 %: drive 1.3)")
for f in (200.0, 500.0, 1000.0, 3000.0):
    mean, peak = wet_amplitude(f)
    g = mean * svf_hp_gain(f, 150.0)
    row = []
    for level in (-18, -12, -6):
        a = 10 ** (level / 20) * g
        thd, _ = thd_of_tanh(a, 1.75)
        row.append(f"{100 * thd:5.2f} %")
    a = 10 ** (-6 / 20) * g
    thd10, _ = thd_of_tanh(a, 1.3)
    print(f"   {f:6.0f} Hz   {db(g):+5.1f} dB (peak {db(peak * svf_hp_gain(f, 150.0)):+5.1f})      "
          f"{' / '.join(row)}      {100 * thd10:5.2f} % at -6")
# the output mixes the wet at -3 dB with the dry at 0 dB, so the THD in the output is about
# 0.707 x wet / |dry + 0.707 wet|; its average over the comb is near 0.707 / 1.22
print("   in the output (Wet -3 dB, Dry 0 dB) the distortion sits about 5 dB under these figures")
for thd_target in (0.003, 0.01):
    # level at which the wet (unity sum) reaches this THD with drive 1.75
    lo, hi = 1e-3, 2.0
    for _ in range(50):
        mid = math.sqrt(lo * hi)
        if thd_of_tanh(mid, 1.75)[0] > thd_target:
            hi = mid
        else:
            lo = mid
    print(f"   the wet reaches {100 * thd_target:.1f} % THD at {db(lo):+.1f} dBFS (drive 1.75)")

# ---------------------------------------------------------------- 2. smooth random
rng = np.random.default_rng(1)
pts = rng.uniform(-1, 1, 4000)
N = 64   # samples per cycle (the shape, not the rate, matters)
f = (np.arange(N) + 0.5) / N


def smoothstep_curve(p):
    a, b = p[:-1, None], p[1:, None]
    return (a + (b - a) * f * f * (3 - 2 * f)).ravel()


def catmull_curve(p):
    p0, p1, p2, p3 = p[:-3, None], p[1:-2, None], p[2:-1, None], p[3:, None]
    return (0.5 * ((2 * p1) + (-p0 + p2) * f + (2 * p0 - 5 * p1 + 4 * p2 - p3) * f * f
                   + (-p0 + 3 * p1 - 3 * p2 + p3) * f ** 3)).ravel()


print("2. Smooth random: the pitch is the delay's slope; how regular is its size from cycle to cycle?")
for name, curve in (("smoothstep (ours)", smoothstep_curve(pts)), ("Catmull-Rom", catmull_curve(pts))):
    slope = np.diff(curve) * N            # per cycle
    mag = np.abs(slope)
    rms = math.sqrt(np.mean(slope ** 2))
    cyc = mag[: (len(mag) // N) * N].reshape(-1, N)
    profile = cyc.mean(axis=0) / rms      # mean |pitch| by place in the cycle
    near_zero = np.mean(mag < 0.1 * rms)
    # how much of |pitch|'s variance is the fixed per-cycle pattern (1 = perfectly periodic)
    periodic = np.var(profile * rms) / np.var(mag)
    print(f"   {name:18s} |pitch| at the points {profile[0]:.2f} x rms, mid-cycle {profile[N // 2]:.2f}; "
          f"time under 10 % of rms {100 * near_zero:4.1f} %; share of |pitch|'s variance that repeats every cycle {100 * periodic:4.1f} %")

# ---------------------------------------------------------------- 3. spread
print("3. Classic, 3 voices: the sum's pitch wobble as a share of one voice's (the mean of the voices' LFOs)")
for spread in (0.0, 0.3, 0.6, 1.0):
    ph = np.array([spread * v / 3 for v in range(3)])
    common = abs(np.mean(np.exp(2j * math.pi * ph)))
    print(f"   Spread {100 * spread:3.0f} %: {100 * common:4.0f} %")
for voices in (2, 4, 6):
    ph = np.array([0.6 * v / voices for v in range(voices)])
    print(f"   {voices} voices at Spread 60 %: {100 * abs(np.mean(np.exp(2j * math.pi * ph))):4.0f} %")

# ---------------------------------------------------------------- 4. flange sweep
print("4. Flange, Delay 7 ms (centre 2.0 ms), Depth 100 % (sweep 95 % of the centre): time the first notch spends per octave")
centre = 0.3 * (10 / 0.3) ** (math.log(7 / 1) / math.log(30 / 1))
t = np.linspace(0, 1, 200000, endpoint=False)
lin = centre * (1 + 0.95 * np.sin(2 * math.pi * t))
lo_d, hi_d = centre * 0.05, centre * 1.95
logd = np.exp(np.log(centre * math.sqrt(0.05 * 1.95)) + 0.5 * np.log(1.95 / 0.05) * np.sin(2 * math.pi * t))
for name, d in (("linear in delay (ours)", lin), ("linear in log delay", logd)):
    notch = 1 / (2 * d * 1e-3)
    edges = 2.0 ** np.arange(np.floor(np.log2(notch.min())), np.ceil(np.log2(notch.max())) + 1)
    hist, _ = np.histogram(notch, edges)
    shares = " ".join(f"{e / 1000:.2g}k:{100 * h / len(t):.0f}%" for e, h in zip(edges, hist))
    print(f"   {name:24s} {shares}")
print(f"   (centre {centre:.2f} ms; first notch {1 / (2 * hi_d * 1e-3):.0f} Hz to {1 / (2 * lo_d * 1e-3):.0f} Hz)")

# ---------------------------------------------------------------- 5. Hermite
print("5. Hermite read at 48 kHz: loss averaged over the fraction, and its swing as the fraction sweeps")


def hermite_response(w, fr):
    z = np.exp(1j * w)
    # taps at x[-1], x0, x1, x2 relative to the read point (x0 at delay floor)
    c = np.array([
        -0.5 * fr + fr * fr - 0.5 * fr ** 3,
        1 - 2.5 * fr * fr + 1.5 * fr ** 3,
        0.5 * fr + 2 * fr * fr - 1.5 * fr ** 3,
        -0.5 * fr * fr + 0.5 * fr ** 3,
    ])
    return sum(c[k] * z ** (1 - k) for k in range(4))


for hz in (5000, 10000, 15000, 18000):
    w = 2 * math.pi * hz / fs
    mags = np.array([abs(hermite_response(w, fr)) for fr in np.linspace(0, 1, 101)])
    lin = np.array([abs(1 - fr + fr * np.exp(-1j * w)) for fr in np.linspace(0, 1, 101)])
    print(f"   {hz / 1000:4.0f} kHz: Hermite mean {db(np.mean(mags)):+.2f} dB, swing {db(mags.max()) - db(mags.min()):.2f} dB;"
          f" linear mean {db(np.mean(lin)):+.2f} dB, swing {db(lin.max()) - db(lin.min()):.2f} dB")
