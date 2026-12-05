# Soul EQ sound model (Phase 6 round 2, docs/research/phase6/sound/eq.md). numpy only.
# 1. Character: EQ's stage (EqDsp::shapeCharacter, ADAA on the whole signal) against Comp's
#    split (CompDsp::CharacterStage::process: x + (shaped - linear)): small-signal response and
#    THD at 1 kHz.
# 2. Dynamic bands on bass: a dynamic bell at its frequency at the defaults (5 ms mean square,
#    Attack 5, Release 80, Range -6, Reach 12, knee 6), THD of the output; with a hold of half the
#    period of the detector's lower edge (MultiComp S1), and with a longer mean square.
# 3. Spectral bands: per-bin gain jitter on steady noise (EqSpectral.cpp runFrame), today
#    against the level smoothed over time and over frequency.
# 4. Auto gain: the pink-weighted trim (EqDsp::updateAutoGain) against BS.1770 loudness on pink
#    noise, and the same trim with K-weighting.
# 5. Minimum phase against analog: the matched bell's phase error near Nyquist (EQ-7's value),
#    and linear phase's pre-ring for a low cut and a kick-drum notch (LinearPhase.cpp design).
import numpy as np

pi = np.pi

# ---------------------------------------------------------------- matched filters (MatchedFilters.cpp)
def map_poles(d1, d0):
    disc = d1 * d1 * 0.25 - d0
    decay = np.exp(-d1 * 0.5)
    if disc < 0:
        return -2 * decay * np.cos(np.sqrt(-disc)), decay * decay
    return -2 * decay * np.cosh(np.sqrt(disc)), decay * decay

def uppers(a1, a2):
    return (1 + a1 + a2) ** 2, (1 - a1 + a2) ** 2, -4 * a2

def phis(w):
    s = np.sin(w / 2); p1 = s * s; p0 = 1 - p1
    return p0, p1, 4 * p0 * p1

def factor(u0, u1, u2, a1, a2):
    r0 = np.sqrt(max(u0, 0)); r1 = np.sqrt(max(u1, 0)); w = 0.5 * (r0 + r1)
    b0 = 0.5 * (w + np.sqrt(max(w * w + u2, 0)))
    return [b0, 0.5 * (r0 - r1), -u2 / (4 * b0), a1, a2]

def invert(s):
    b0, b1, b2, a1, a2 = s
    return [1 / b0, a1 / b0, a2 / b0, b1 / b0, b2 / b0]

def matched_boost(w, g, q):
    a1, a2 = map_poles(w / q, w * w); A0, A1, A2 = uppers(a1, a2); p0, p1, p2 = phis(w)
    r1 = (A0 * p0 + A1 * p1 + A2 * p2) * g * g
    r2 = (-A0 + A1 + 4 * (p0 - p1) * A2) * g * g
    B2 = (r1 - r2 * p1 - A0) / (4 * p1 * p1)
    B1 = r2 + A0 + 4 * (p1 - p0) * B2
    return factor(A0, B1, B2, a1, a2)

def bell(fs, hz, db, q):
    w = 2 * pi * min(hz, 0.48 * fs) / fs
    boost = 10 ** (abs(db) / 20)
    s = matched_boost(w, boost, q * np.sqrt(boost))
    return invert(s) if db < 0 else s

def band_pass(fs, hz, q):
    w = 2 * pi * hz / fs
    a1, a2 = map_poles(w / q, w * w); A0, A1, A2 = uppers(a1, a2); p0, p1, p2 = phis(w)
    r1 = A0 * p0 + A1 * p1 + A2 * p2
    r2 = -A0 + A1 + 4 * (p0 - p1) * A2
    B2 = (r1 - r2 * p1) / (4 * p1 * p1)
    B1 = r2 + 4 * (p1 - p0) * B2
    b1 = -0.5 * np.sqrt(max(B1, 0)); b0 = 0.5 * (np.sqrt(max(B2 + b1 * b1, 0)) - b1)
    return [b0, b1, -b0 - b1, a1, a2]

def high_pass(fs, hz, q):
    w = 2 * pi * hz / fs
    a1, a2 = map_poles(w / q, w * w); A0, A1, A2 = uppers(a1, a2); p0, p1, p2 = phis(w)
    b0 = q * np.sqrt(A0 * p0 + A1 * p1 + A2 * p2) / (4 * p1)
    return [b0, -2 * b0, b0, a1, a2]

def analog_power(n2, n1, n0, d1, d0, w):
    return ((n0 - n2 * w * w) ** 2 + (n1 * w) ** 2) / ((d0 - w * w) ** 2 + (d1 * w) ** 2)

def matched_low_pass(fs, hz, q):
    w = 2 * pi * hz / fs
    a1, a2 = map_poles(w / q, w * w); A0, A1, A2 = uppers(a1, a2)
    def target(wm):
        p0, p1, p2 = phis(wm)
        return (A0 * p0 + A1 * p1 + A2 * p2) * analog_power(0, 0, w * w, w / q, w * w, wm) - A0 * p0, (p0, p1, p2)
    wl = min(max(w, 0.6 * pi), 0.7 * pi); wh = 0.9 * pi
    r1, (l0, l1, l2) = target(wl); r2, (h0, h1, h2) = target(wh)
    det = l1 * h2 - l2 * h1
    return factor(A0, (r1 * h2 - l2 * r2) / det, (l1 * r2 - h1 * r1) / det, a1, a2)

def response(sections, f, fs):
    z1 = np.exp(-1j * 2 * pi * np.asarray(f) / fs); z2 = z1 * z1
    h = np.ones_like(z1)
    for b0, b1, b2, a1, a2 in sections:
        h = h * (b0 + b1 * z1 + b2 * z2) / (1 + a1 * z1 + a2 * z2)
    return h

def run_sections(x, sections):
    """TDF-II, as EqDsp's runBand."""
    y = np.array(x, dtype=float)
    for b0, b1, b2, a1, a2 in sections:
        z0 = z1 = 0.0; out = np.empty_like(y)
        for i, v in enumerate(y):
            o = b0 * v + z0; z0 = b1 * v - a1 * o + z1; z1 = b2 * v - a2 * o; out[i] = o
        y = out
    return y

def harmonics(y, f, fs, n=6):
    seg = y[len(y) // 2:]; win = np.blackman(len(seg))
    S = np.abs(np.fft.rfft(seg * win))
    k = lambda ff: int(round(ff * len(seg) / fs))
    return [S[max(k(f * m) - 4, 0):k(f * m) + 5].max() for m in range(1, n + 1)]

def thd_db(y, f, fs):
    h = harmonics(y, f, fs)
    return 20 * np.log10(np.sqrt(sum(v * v for v in h[1:])) / h[0] + 1e-300)

# ---------------------------------------------------------------- 1. Character
def soft(u, a): r = u / a; return u / np.sqrt(1 + r * r)
def soft_int(u, a): r = u / a; return u * u / (np.sqrt(1 + r * r) + 1)

def character(x, warm, fs, split):
    d = 10 ** ((-3 if warm else -9) / 20); neg = 4.0 if warm else 1.0
    shape = lambda u: soft(u, neg if u < 0 else 1.0)
    integ = lambda u: soft_int(u, neg if u < 0 else 1.0)
    dc = np.exp(-2 * pi * 5 / fs)
    prev_u = prev_i = 0.0; di = do = 0.0
    y = np.empty_like(x)
    for n, v in enumerate(x):
        u = d * v; I = integ(u); diff = u - prev_u
        s = shape(0.5 * (u + prev_u)) if abs(diff) < 1e-6 else (I - prev_i) / diff
        lin = 0.5 * (u + prev_u)
        prev_u, prev_i = u, I
        if split:
            added = (s - lin) / d
            if warm:
                o = added - di + dc * do; di = added; do = o; added = o
            y[n] = v + added
        else:
            o = s / d
            if warm:
                r = o - di + dc * do; di = o; do = r; o = r
            y[n] = o
    return y

print("1. Character, small-signal response (a -40 dBFS sine), dB")
for fs in (44100.0, 48000.0, 192000.0):
    row = []
    for f in (1000, 5000, 10000, 15000, 20000):
        t = np.arange(int(fs * 0.1)) / fs; x = 0.01 * np.sin(2 * pi * f * t)
        y = character(x, False, fs, split=False)
        g = np.sqrt(np.mean(y[len(y) // 2:] ** 2)) / np.sqrt(np.mean(x[len(x) // 2:] ** 2))
        row.append(f"{f / 1000:g}k {20 * np.log10(g):6.2f}")
    print(f"  Subtle, today, {fs / 1000:g} kHz ({'4x' if fs > 100000 else 'Off'}): " + "  ".join(row))
for f in (10000, 20000):
    fs = 48000.0; t = np.arange(int(fs * 0.1)) / fs; x = 0.01 * np.sin(2 * pi * f * t)
    y = character(x, False, fs, split=True)
    g = np.sqrt(np.mean(y[len(y) // 2:] ** 2)) / np.sqrt(np.mean(x[len(x) // 2:] ** 2))
    print(f"  Subtle, split, 48 kHz: {f / 1000:g}k {20 * np.log10(g):6.3f} dB")

print("   theory cos(w/2): 48 kHz 10k %.2f, 16k %.2f, 20k %.2f; 44.1 kHz 10k %.2f, 16k %.2f, 20k %.2f dB" % tuple(
    20 * np.log10(np.cos(pi * f / fs)) for fs in (48000.0, 44100.0) for f in (10000, 16000, 20000)))

print("   pink noise at -18 dBFS rms, 48 kHz: level change per octave band, Subtle today / split")
rng = np.random.default_rng(3)
fs = 48000.0; N = 1 << 17
spec = (rng.standard_normal(N // 2 + 1) + 1j * rng.standard_normal(N // 2 + 1)) / np.sqrt(np.maximum(np.arange(N // 2 + 1), 1))
spec[0] = 0; pink = np.fft.irfft(spec, N); pink *= 10 ** (-18 / 20) / np.sqrt(np.mean(pink ** 2))
outs = [character(pink, False, fs, False), character(pink, False, fs, True)]
P = np.abs(np.fft.rfft(pink)) ** 2; fr = np.fft.rfftfreq(N, 1 / fs)
for lo in (1000, 2000, 4000, 8000, 16000):
    m = (fr >= lo) & (fr < min(2 * lo, 22000))
    vals = [10 * np.log10(np.sum(np.abs(np.fft.rfft(o))[m] ** 2) / np.sum(P[m])) for o in outs]
    print(f"     {lo / 1000:g}-{min(2 * lo, 22000) / 1000:g} kHz: {vals[0]:6.2f} / {vals[1]:6.2f}")

print("   THD and H2/H3 at 1 kHz, 48 kHz Off (today / split)")
for warm in (False, True):
    for lvl in (-18, -12, -6):
        fs = 48000.0; t = np.arange(int(fs * 0.5)) / fs; x = 10 ** (lvl / 20) * np.sin(2 * pi * 1000 * t)
        r = []
        for split in (False, True):
            y = character(x, warm, fs, split); h = harmonics(y, 1000, fs)
            r.append("THD %.3f %%, H2 %.1f, H3 %.1f dB" % (100 * np.sqrt(sum(v * v for v in h[1:])) / h[0],
                                                          20 * np.log10(h[1] / h[0] + 1e-300), 20 * np.log10(h[2] / h[0] + 1e-300)))
        print(f"     {'Warm' if warm else 'Subtle'} {lvl} dBFS: " + " | ".join(r))

# ---------------------------------------------------------------- 2. Dynamic bands on bass
def knee_past(d, knee=6.0):
    h = knee / 2
    if d <= -h: return 0.0
    if d < h: return (d + h) ** 2 / (2 * knee)
    return d

def dynamic_bell(x, fs, hz, q=1.0, thr=-24.0, rng_db=-6.0, att=5.0, rel=80.0, reach=12.0,
                 window_ms=5.0, hold_ms=0.0, detector="bell"):
    """EqDsp::runDetectors and updateBands for one Stereo bell (mono here): the change, every
    8 samples, applied as the bell's gain at each 16-sample step, coefficients ramped linearly."""
    if detector == "bell":
        det = [band_pass(fs, hz, q)] * 2
    else:                       # low shelf: a 2nd-order low pass at Freq
        det = [matched_low_pass(fs, hz, 0.7071067811865476)]
    d = run_sections(x, det)
    lc = np.exp(-1 / (window_ms * 1e-3 * fs))
    a = np.exp(-8 / (att * 1e-3 * fs)); r = np.exp(-8 / (rel * 1e-3 * fs))
    H = int(round(hold_ms * 1e-3 * fs / 8))
    ms = 0.0; ch = 0.0; hc = 0
    change = np.empty(len(x))
    for i, v in enumerate(d):
        ms = v * v + lc * (ms - v * v)
        if i % 8 == 0:
            lvl = 10 * np.log10(ms + 1e-30)
            target = rng_db * min(1.0, knee_past(lvl - thr) / reach)
            rising = abs(target) > abs(ch)
            if H > 0:
                # the hold restarts whenever the target reaches the change (>=, so a target held
                # at the full Range keeps it), as MultiComp S1's
                if abs(target) >= abs(ch): hc = H
                elif hc > 0:
                    hc -= 1; change[i] = ch; continue
            c = a if rising else r
            ch = target + c * (ch - target)
        change[i] = ch
    # the band: TDF-II with coefficients ramped over each 16-sample step
    y = np.empty_like(x); z0 = z1 = 0.0
    cur = np.array(bell(fs, hz, 0.0, q)) if True else None
    for s in range(0, len(x), 16):
        new = np.array(bell(fs, hz, change[s], q)) if abs(change[s]) > 1e-9 else np.array([1.0, 0, 0, 0, 0])
        for j in range(16):
            n = s + j
            if n >= len(x): break
            b0, b1, b2, a1, a2 = cur + (new - cur) * (j + 1) / 16
            v = x[n]; o = b0 * v + z0; z0 = b1 * v - a1 * o + z1; z1 = b2 * v - a2 * o; y[n] = o
        cur = new
    return y, change

def lower_edge(hz, q):
    return hz * (np.sqrt(1 + 1 / (4 * q * q)) - 1 / (2 * q))

print("\n2. Dynamic bell at its own frequency, Q 1, defaults; sine 6 dB past Threshold (-15 dBFS peak)")
print("   THD of the output, dB (and the change's swing, dB peak to peak)")
fs = 48000.0
for f in (40, 60, 100, 200, 500, 1000):
    t = np.arange(int(fs * 1.2)) / fs; x = 10 ** (-15 / 20) * np.sin(2 * pi * f * t)
    row = []
    variants = [("today", {}), ("hold, half period of lower edge", dict(hold_ms=1000 / (2 * lower_edge(f, 1.0)))),
                ("mean square 20 ms", dict(window_ms=20.0))]
    for label, kw in variants:
        y, c = dynamic_bell(x, fs, f, **kw)
        tail = c[len(c) // 2:]
        row.append(f"{label}: {thd_db(y, f, fs):7.1f} ({tail.max() - tail.min():.2f})")
    print(f"   {f:5d} Hz  " + " | ".join(row))

print("   Fast settings (Attack 1 ms, Release 20 ms), the same sine")
for f in (60, 100, 200):
    t = np.arange(int(fs * 1.2)) / fs; x = 10 ** (-15 / 20) * np.sin(2 * pi * f * t)
    row = []
    for label, kw in [("today", {}), ("hold", dict(hold_ms=1000 / (2 * lower_edge(f, 1.0))))]:
        y, c = dynamic_bell(x, fs, f, att=1.0, rel=20.0, **kw)
        row.append(f"{label}: {thd_db(y, f, fs):7.1f}")
    print(f"   {f:5d} Hz  " + " | ".join(row))

print("   Hardest settings: Reach 3, Range -12, Attack 0.1 ms, Release 20 ms, sine 3 dB past Threshold")
for f in (40, 60, 100, 200):
    t = np.arange(int(fs * 1.2)) / fs; x = 10 ** (-18 / 20) * np.sin(2 * pi * f * t)
    row = []
    for label, kw in [("today", {}), ("hold, half period", dict(hold_ms=1000 / (2 * lower_edge(f, 1.0)))),
                      ("hold, one period", dict(hold_ms=1000 / lower_edge(f, 1.0)))]:
        y, c = dynamic_bell(x, fs, f, att=0.1, rel=20.0, reach=3.0, rng_db=-12.0, **kw)
        tail = c[len(c) // 2:]
        row.append(f"{label}: {thd_db(y, f, fs):7.1f} ({tail.max() - tail.min():.2f})")
    print(f"   {f:5d} Hz  " + " | ".join(row))

print("   Onset: a 100 Hz tone burst 12 dB past Threshold, ms until the change is within 1 dB of its final value")
f = 100; t = np.arange(int(fs * 0.6)) / fs
x = np.where(t > 0.1, 10 ** (-9 / 20), 0.0) * np.sin(2 * pi * f * t)
for label, kw in [("today", {}), ("hold", dict(hold_ms=1000 / (2 * lower_edge(f, 1.0)))), ("mean square 20 ms", dict(window_ms=20.0))]:
    y, c = dynamic_bell(x, fs, f, **kw)
    final = c[-2000:].mean(); start = int(0.1 * fs)
    k = next(i for i in range(start, len(c)) if abs(c[i] - final) < 1.0 and all(abs(c[j] - final) < 1.0 for j in range(i, min(i + 2400, len(c)))))
    print(f"     {label}: {1000 * (k - start) / fs:.1f} ms (final {final:.2f} dB)")

print("   Release after the burst ends: ms until the change is under 1 dB (Release 80)")
x = np.where((t > 0.1) & (t < 0.35), 10 ** (-9 / 20), 0.0) * np.sin(2 * pi * f * t)
for label, kw in [("today", {}), ("hold, half period", dict(hold_ms=1000 / (2 * lower_edge(f, 1.0)))),
                  ("hold, one period", dict(hold_ms=1000 / lower_edge(f, 1.0)))]:
    y, c = dynamic_bell(x, fs, f, **kw)
    end = int(0.35 * fs); k = next(i for i in range(end, len(c)) if abs(c[i]) < 1.0)
    print(f"     {label}: {1000 * (k - end) / fs:.1f} ms")

print("   Low shelf dynamic (band 1's default type, 80 Hz, detector a low pass at Freq), 50 Hz sine")
for f, hz in ((50, 80.0), (40, 80.0)):
    t = np.arange(int(fs * 1.2)) / fs; x = 10 ** (-15 / 20) * np.sin(2 * pi * f * t)
    # the shelf's dynamic change is applied to a low shelf, but the distortion comes from the
    # change's ripple; a bell at the tone measures it the same way
    row = []
    for label, kw in [("today", {}), ("hold, half period of Freq/2", dict(hold_ms=1000 / (2 * hz / 2)))]:
        y, c = dynamic_bell(x, fs, f, detector="lowpass", **kw)
        tail = c[len(c) // 2:]
        row.append(f"{label}: swing {tail.max() - tail.min():.2f} dB, THD {thd_db(y, f, fs):6.1f}")
    print(f"     {f} Hz: " + " | ".join(row))

# ---------------------------------------------------------------- 3. Spectral bands
print("\n3. Spectral band on steady pink noise (1024 points, hop 256, sqrt-Hann), a bell at 2 kHz Q 1,")
print("   Threshold at the bins' median level, Range -6, Reach 12, Attack 5, Release 80")
fs = 48000.0; Nf = 1024; hop = 256
win = np.sqrt(0.5 - 0.5 * np.cos(2 * pi * np.arange(Nf) / Nf))
# calibration as SpectralStage::prepare
k0 = Nf // 8; tot = 0.0
for off in (0.0, 0.5):
    xx = win * np.cos(2 * pi * (k0 + off) * np.arange(Nf) / Nf); X = np.fft.rfft(xx)
    tot += 0.5 * np.sum(np.abs(X[k0 - 1:k0 + 2]) ** 2)
cal = 0.5 / tot
N = 1 << 18
spec = (rng.standard_normal(N // 2 + 1) + 1j * rng.standard_normal(N // 2 + 1)) / np.sqrt(np.maximum(np.arange(N // 2 + 1), 1))
spec[0] = 0; noise = np.fft.irfft(spec, N); noise *= 10 ** (-18 / 20) / np.sqrt(np.mean(noise ** 2))
frames = np.array([np.fft.rfft(win * noise[s:s + Nf]) for s in range(0, N - Nf, hop)])
pw = np.abs(frames) ** 2
three = pw.copy(); three[:, 1:] += pw[:, :-1]; three[:, :-1] += pw[:, 1:]
levels = 10 * np.log10(three * cal + 1e-30)
binhz = fs / Nf; kb = np.arange(Nf // 2 + 1); fb = kb * binhz
wb = np.abs(np.log(np.abs(response([bell(fs, 2000, -12, 1.0)], np.maximum(fb, 1), fs))))
wb /= wb.max()                       # the band's normalised shape (updateWeights)
band = wb > 0.5
a = np.exp(-hop / (5e-3 * fs)); r = np.exp(-hop / (80e-3 * fs))

def spectral_changes(lv, thr):
    ch = np.zeros(lv.shape[1]); out = np.empty_like(lv)
    for t_, row in enumerate(lv):
        d = row - thr; h = 3.0
        past = np.where(d <= -h, 0.0, np.where(d < h, (d + h) ** 2 / 12.0, d))
        target = -6.0 * np.minimum(1.0, past / 12.0) * wb
        c = np.where(np.abs(target) > np.abs(ch), a, r)
        ch = target + c * (ch - target); out[t_] = ch
    return out

thr = np.median(levels[:, band])
variants = {"today (3-bin power, no time average)": levels}
sm = three.copy(); al = np.exp(-hop / (20e-3 * fs))
for t_ in range(1, len(sm)): sm[t_] = sm[t_] + al * (sm[t_ - 1] - sm[t_])
variants["power averaged over 20 ms"] = 10 * np.log10(sm * cal + 1e-30)
# 1/6-octave smoothing of the power across bins, as well as the 20 ms
oct6 = np.empty_like(sm)
for k in range(sm.shape[1]):
    lo = int(np.floor(k * 2 ** (-1 / 12))); hi = int(np.ceil(k * 2 ** (1 / 12)))
    lo = min(lo, k - 1) if k > 1 else 0; hi = max(hi, k + 1)
    oct6[:, k] = sm[:, max(lo, 0):min(hi, sm.shape[1] - 1) + 1].mean(axis=1) * 3
variants["20 ms and 1/6 octave"] = 10 * np.log10(oct6 * cal + 1e-30)
fo = np.empty_like(three)
for k in range(three.shape[1]):
    lo = int(np.floor(k * 2 ** (-1 / 12))); hi = int(np.ceil(k * 2 ** (1 / 12)))
    lo = min(lo, k - 1) if k > 1 else 0; hi = max(hi, k + 1)
    fo[:, k] = three[:, max(lo, 0):min(hi, three.shape[1] - 1) + 1].mean(axis=1)
variants["1/6 octave only (no time average)"] = 10 * np.log10(fo * cal + 1e-30)
for label, lv in variants.items():
    thr_v = np.median(lv[:, band])
    ch = spectral_changes(lv, thr_v)[20:, band]
    g = 10 ** (ch / 20)
    fluct = np.mean((g - g.mean(axis=0)) ** 2) / np.mean(g.mean(axis=0) ** 2)
    frame_step = np.abs(np.diff(ch, axis=0))
    print(f"   {label}: mean change {ch.mean():.2f} dB, per-bin swing (std) {ch.std(axis=0).mean():.2f} dB, "
          f"frame-to-frame step median {np.median(frame_step):.2f} dB, random part {10 * np.log10(fluct):.1f} dB under the signal")

# ---------------------------------------------------------------- 4. Auto gain
print("\n4. Auto gain on pink noise: loudness change after the trim (BS.1770 K-weighting), dB")
fs = 48000.0
# BS.1770-4 K-weighting at 48 kHz
kshelf = [1.53512485958697, -2.69169618940638, 1.19839281085285, -1.69065929318241, 0.73248077421585]
krlb = [1.0, -2.0, 1.0, -1.99004745483398, 0.99007225036621]
fgrid = 20 * 1000 ** ((np.arange(2000) + 0.5) / 2000)        # log spaced: pink weighting
kw = np.abs(response([kshelf, krlb], fgrid, fs)) ** 2

def shelf_sections(fs, hz, db, q, high, order=2):
    # MatchedFilters.cpp addShelf, order 2 only (one matched section)
    w = 2 * pi * hz / fs; gain = 10 ** (db / 20)
    radius = gain ** (1 / (2 * order))
    pole = (radius if high else 1 / radius) * w; zero = (1 / radius if high else radius) * w
    damping = np.cos(pi / 4) * 0.7071067811865476 / q
    swap = zero < pole; low, hi_ = (zero, pole) if swap else (pole, zero)
    an = (1.0, 2 * damping * hi_, hi_ * hi_, 2 * damping * low, low * low)
    a1, a2 = map_poles(an[3], an[4]); A0, A1, A2 = uppers(a1, a2)
    wm = min(w, 0.95 * pi); p0, p1, p2 = phis(wm)
    B0 = A0 * analog_power(*an, 0.0); B1 = A1 * analog_power(*an, pi)
    rr = (A0 * p0 + A1 * p1 + A2 * p2) * analog_power(*an, wm)
    s = factor(B0, B1, (rr - B0 * p0 - B1 * p1) / p2, a1, a2)
    if swap: s = invert(s)
    sc = gain ** (2 / order) if high else 1.0
    s[0] *= sc; s[1] *= sc; s[2] *= sc
    return [s]

cases = [("low shelf 100 Hz +6", shelf_sections(fs, 100, 6, 0.707, False)),
         ("low shelf 100 Hz -6", shelf_sections(fs, 100, -6, 0.707, False)),
         ("high shelf 8 kHz +6", shelf_sections(fs, 8000, 6, 0.707, True)),
         ("high shelf 12 kHz +3 (Air)", shelf_sections(fs, 12000, 3, 0.707, True)),
         ("bell 3 kHz +6 Q 1", [bell(fs, 3000, 6, 1.0)]),
         ("bell 250 Hz -6 Q 1", [bell(fs, 250, -6, 1.0)]),
         ("high pass 100 Hz 12 dB/oct", [high_pass(fs, 100, 0.7071067811865476)]),
         ("bell 60 Hz +6 Q 1", [bell(fs, 60, 6, 1.0)])]
mixw = (fgrid / 1000.0) ** (-0.15)   # 1.5 dB/oct steeper than pink: Pro-Q's 4.5 dB/oct analyser tilt
print("   curve: pink-weighted trim | loudness change left after it | after a K-weighted trim || on a mix-like spectrum (4.5 dB/oct): left after pink trim | after K trim")
for label, secs in cases:
    p = np.abs(response(secs, fgrid, fs)) ** 2
    trim_pink = -10 * np.log10(p.mean())
    lu_change = 10 * np.log10(np.sum(kw * p) / np.sum(kw))      # pink noise: equal weight per log step
    left = lu_change + trim_pink
    trim_k = -lu_change
    lu_mix = 10 * np.log10(np.sum(kw * mixw * p) / np.sum(kw * mixw))
    print(f"   {label:28s} {trim_pink:6.2f} | {left:+6.2f} | {lu_change + trim_k:+.2f} || {lu_mix + trim_pink:+6.2f} | {lu_mix + trim_k:+6.2f}")

# ---------------------------------------------------------------- 5. Phase and pre-ring
print("\n5a. Matched bell phase against its analog prototype (minimum phase, 48 kHz), degrees")
fs = 48000.0
for hz, db in ((5000, 6), (10000, 6), (15000, 6), (10000, -12)):
    s = bell(fs, hz, db, 1.0)
    w0 = 2 * pi * hz; A = np.sqrt(10 ** (abs(db) / 20)); qq = 1.0 * A
    row = []
    for f in (2000, 5000, 10000, 15000, 18000):
        sj = 1j * 2 * pi * f
        ha = (sj * sj + sj * w0 * A / qq + w0 * w0) / (sj * sj + sj * w0 / (A * qq) + w0 * w0)
        if db < 0: ha = 1 / ha
        hd = response([s], f, fs)
        row.append(f"{f / 1000:g}k {np.degrees(np.angle(hd / ha)):+6.2f}")
    print(f"   {hz / 1000:g} kHz {db:+d} dB: " + "  ".join(row))

print("5b. Linear phase pre-ring (LinearPhase.cpp: sampled magnitude, centred, Blackman over L)")
def linear_fir(secs, L, fs):
    f = np.arange(L // 2 + 1) * fs / L
    mag = np.abs(response(secs, f, fs))
    h = np.fft.irfft(mag, L); h = np.roll(h, L // 2) * np.blackman(L)
    return h
for label, secs in (("80 Hz high pass 24 dB/oct", [high_pass(fs, 80, 0.5411961), high_pass(fs, 80, 1.3065630)]),
                    ("250 Hz Q 4 -4 dB cut (the kick's box)", [bell(fs, 250, -4, 4.0)]),
                    ("60 Hz Q 2 +6 dB", [bell(fs, 60, 6, 2.0)])):
    for L in (2048, 8192):
        h = linear_fir(secs, L, fs); c = L // 2
        box = int(fs / 1000)
        env = np.sqrt(np.convolve(h * h, np.ones(box) / box, mode="same"))
        above = np.nonzero(env[:c] > env.max() * 10 ** (-60 / 20))[0]
        span = (c - above[0]) / fs * 1000 if len(above) else 0.0
        e_pre = np.sum(h[:c] ** 2) / np.sum(h ** 2)
        print(f"   {label}, {L}: 1 ms RMS of the pre-ring above -60 dB of the peak from {span:.1f} ms before; "
              f"{10 * np.log10(e_pre):.1f} dB of the response's energy comes first")
