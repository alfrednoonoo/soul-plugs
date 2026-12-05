# Soul DS sound model (Phase 6 round 2, docs/research/phase6/sound/ds.md).
# A line-by-line port of fancy::dsp::DeEsser's detector and Split (Band) path
# (fancy-core/src/DeEsser.cpp:529-603, the bell :255-262 and :845-850) at 48 kHz and DS's
# defaults: Threshold -28 dB relative, Freq 6.2 kHz, Width 1 oct, 12 dB/oct, Range -12 dB, Attack 0.5 ms, Release 60 ms,
# one detector (the test voice is the same on both channels), Split, Band.
# The signal: the DS tests' synthetic voice (tests/DeEsserSignals.h, Voice(-18 dB, bursts -6 dB)):
# a 150 Hz sawtooth through formants at 700, 1200 and 2500 Hz, 400 ms of vowel then a 100 ms "s"
# burst (noise, 4th-order 5-9 kHz), repeated. Its full-band vowel figure, -0.21 dB, is the one CI
# prints (`ds default`), so the port matches. The test measures the vowels full band; here their
# 4-9 kHz is measured too, which is what a Split cut dulls.
# 1. The detector's level (relative) on vowels and on the "s": as built (peak held 1 ms, then
#    falling 20 dB/s), the fall at 200 dB/s, and S1 (the band's RMS over 5 ms), at 12 and 24 dB/oct.
# 2. At the defaults: the cut on the vowels.
# 3. Each detector at the Threshold that cuts the "s" by 6 dB (Range -24 so Range never decides):
#    the vowels' 4-9 kHz loss, the first 150 ms after each "s", and Release's reach.
# 4. The "s" onset (its first 10 ms) with Lookahead 0, 1, 2 and 5 ms.
# 5. Shelf mode's cut, x + (g - 1) * HP2(x) (DeEsser.cpp:841, :850), against a shelf (S2).
import math
import numpy as np

fs = 48000.0
rng = np.random.default_rng(7)


def coef(ms):
    s = ms * 1e-3 * fs
    return 1.0 - math.exp(-1.0 / s) if s > 0 else 1.0


def q_for_width(octaves):
    r = 2.0 ** octaves
    return math.sqrt(r) / (r - 1.0)


def reduction_curve(level, thr, slope=0.875, knee=6.0):
    over = level - thr
    h = 0.5 * knee
    if over <= -h:
        return 0.0
    if over >= h:
        return slope * over
    x = over + h
    return slope * x * x / (2 * knee)


class Svf:
    def __init__(self):
        self.ic1 = self.ic2 = 0.0

    def tick(self, a1, a2, a3, k, x):
        v3 = x - self.ic2
        v1 = a1 * self.ic1 + a2 * v3
        v2 = self.ic2 + a2 * self.ic1 + a3 * v3
        self.ic1 = 2 * v1 - self.ic1
        self.ic2 = 2 * v2 - self.ic2
        return v1, v2  # band, low


def bandpass(x, f, q):
    g = math.tan(math.pi * f / fs)
    k = 1 / q
    a1 = 1 / (1 + g * (g + k)); a2 = g * a1; a3 = g * a2
    s = Svf(); y = np.empty_like(x)
    for i, v in enumerate(x):
        y[i] = k * s.tick(a1, a2, a3, k, v)[0]
    return y


def de_ess(x, threshold=-28.0, rng_db=-12.0, attack=0.5, release=60.0, freq=6200.0, width=1.0,
           relative=True, fall_db_s=20.0, detector="peak", stages=1, levels=None, rms_ms=5.0, full_ms=50.0, lookahead_ms=0.0):
    """Returns (output, reduction in dB per sample). detector: 'peak' (as built, falling fall_db_s),
    'rms' (S1) or 'fastpeak' (a 1 ms hold then a 5 ms fall, tried and not proposed)."""
    q = q_for_width(width)
    g = math.tan(math.pi * freq / fs)
    k = 1 / q
    a1 = 1 / (1 + g * (g + k)); a2 = g * a1; a3 = g * a2
    det = [Svf() for _ in range(stages)]; split = Svf()
    hold_n = int(0.001 * fs); fall = fall_db_s / fs; rms_c = coef(full_ms)
    att, rel = coef(attack), coef(release)
    peak, hold_left, ms, env = -200.0, 0, 0.0, 0.0
    env1 = 0.0
    msq = 0.0; rms_band_c = coef(rms_ms)
    out = np.empty_like(x); red = np.empty_like(x)
    la = int(round(lookahead_ms * 1e-3 * fs))
    for i, v in enumerate(x):
        band = v
        for d in det:
            band = k * d.tick(a1, a2, a3, k, band)[0]
        mag = abs(band)
        db = 20 * math.log10(mag) if mag > 1e-10 else -200.0
        if detector == "peak":
            if db >= peak:
                peak = db; hold_left = hold_n
            elif hold_left > 0:
                hold_left -= 1
            else:
                peak = max(db, peak - fall)
            lev = peak
        elif detector == "rms":
            # S1: the band's mean square over rms_ms (a one-pole), in dB, so the level is the band's
            # energy, as the full-band reference is, and it ends with the "s"; Release sets the rest.
            msq += (band * band - msq) * rms_band_c
            lev = 10 * math.log10(msq + 1e-30)
        else:
            # Tried: a 1 ms peak hold, then a fast (5 ms) envelope of the band level, so the
            # level ends with the "s" and Release (the follower) sets how the cut lets go.
            if mag >= env1:
                env1 = mag; hold_left = hold_n
            elif hold_left > 0:
                hold_left -= 1
            else:
                env1 += (mag - env1) * coef(5.0)
            lev = 20 * math.log10(env1) if env1 > 1e-10 else -200.0
        ms += (v * v - ms) * rms_c
        full = max(-60.0, 10 * math.log10(ms + 1e-30))
        level = lev - full if relative else lev
        if levels is not None:
            levels.append(level)
        target = min(reduction_curve(level, threshold), -rng_db)
        target = max(0.0, target)
        env += (att if target > env else rel) * (target - env)
        gain = 10 ** (-env / 20)
        # Split, Band: the bell widens with the cut (DeEsser.cpp:255-262, :656-657).
        kb = 1.0 / (q * math.sqrt(max(gain, 1e-6)))
        b1 = 1 / (1 + g * (g + kb)); b2 = g * b1; b3 = g * b2
        a = x[i - la] if i >= la else 0.0   # the audio waits the lookahead; the detector doesn't
        bp = kb * split.tick(b1, b2, b3, kb, a)[0]
        out[i] = a + (gain - 1) * bp
        red[i] = env
    return out, red



def svf_set(f, q):
    g = math.tan(math.pi * f / fs); k = 1 / q
    a1 = 1 / (1 + g * (g + k)); a2 = g * a1; a3 = g * a2
    return a1, a2, a3, k


def test_voice(level_db=-18.0, burst_db=-6.0, seconds=4.0):
    n = int(seconds * fs)
    t = np.arange(n)
    phase = np.mod(t * 150.0 / fs, 1.0)
    saw = 2 * phase - 1
    v = np.zeros(n)
    for (f, q, w) in ((700, 5, 1.0), (1200, 6, 0.5), (2500, 8, 0.5)):
        c = svf_set(f, q); flt = Svf()
        v += w * np.array([flt.tick(*c[:3], c[3], x)[0] for x in saw])
    w = rng.standard_normal(n)
    def hp(x, f):
        g = math.tan(math.pi * f / fs); k = 1 / 0.7071
        a1 = 1 / (1 + g * (g + k)); a2 = g * a1; a3 = g * a2; flt = Svf(); y = np.empty_like(x)
        for i, u in enumerate(x):
            b, l = flt.tick(a1, a2, a3, k, u); y[i] = u - k * b - l
        return y
    def lp(x, f):
        g = math.tan(math.pi * f / fs); k = 1 / 0.7071
        a1 = 1 / (1 + g * (g + k)); a2 = g * a1; a3 = g * a2; flt = Svf(); y = np.empty_like(x)
        for i, u in enumerate(x):
            y[i] = flt.tick(a1, a2, a3, k, u)[1]
        return y
    noise = lp(lp(hp(hp(w, 5000), 5000), 9000), 9000)
    rms = lambda a: math.sqrt(np.mean(a ** 2))
    vs = 10 ** (level_db / 20) / rms(v)
    bs = vs * rms(v) / rms(noise) * 10 ** (burst_db / 20)
    period, blen = int(0.5 * fs), int(0.1 * fs)
    burst = (t % period) >= period - blen
    x = np.where(burst, noise * bs, v * vs)
    ends = [k * period for k in range(2, int(seconds / 0.5))]   # burst ends (skip the first period)
    return x, ends, period, blen


x, ends, period, blen = test_voice()
print("Test voice: vowels' 6.2 kHz band (1 oct) %.1f dB under their full band"
      % (10 * math.log10(np.mean(bandpass(x[int(0.05 * fs):int(0.4 * fs)], 6200, q_for_width(1)) ** 2) / np.mean(x[int(0.05 * fs):int(0.4 * fs)] ** 2))))


def seg_db(a, b, segs, filt):
    ea = sum(np.sum(filt(a[s:e]) ** 2) for s, e in segs)
    eb = sum(np.sum(filt(b[s:e]) ** 2) for s, e in segs)
    return 10 * math.log10(eb / ea)


hf = lambda a: bandpass(bandpass(a, 6000, 0.9), 6000, 0.9)
full = lambda a: a
vowel_segs = [(e + int(0.05 * fs), e + period - blen) for e in ends[:-1]]
early_segs = [(e, e + int(0.15 * fs)) for e in ends[:-1]]
late_segs = [(e + int(0.25 * fs), e + period - blen) for e in ends[:-1]]
burst_segs = [(e - blen, e) for e in ends]


def thr_for_cut(xx, segs, kw, cut=-6.0):
    lo, hi = -40.0, 20.0
    for _ in range(12):
        mid = (lo + hi) / 2
        y, _ = de_ess(xx, threshold=mid, rng_db=-24.0, **kw)
        if seg_db(xx, y, segs, hf) < cut:
            lo = mid
        else:
            hi = mid
    return lo


detectors = [("as built (peak, 20 dB/s)", dict()), ("peak, 200 dB/s", dict(fall_db_s=200.0)),
             ("as built, 24 dB/oct", dict(stages=2)), ("S1: band RMS 5 ms", dict(detector="rms")),
             ("S1, 24 dB/oct", dict(detector="rms", stages=2)), ("S1, full band over 5 ms", dict(detector="rms", full_ms=5.0))]

print("\n1. Detector level, relative dB: vowels (p90) and the 's' (p10, after its first 10 ms)")
for name, kw in detectors:
    lv = []
    de_ess(x, levels=lv, **kw)
    lv = np.array(lv)
    vs = np.concatenate([lv[a:b] for a, b in vowel_segs])
    bs = np.concatenate([lv[e - blen + int(0.01 * fs):e] for e in ends])
    print("%-28s vowels median %6.1f p90 %6.1f | s median %6.1f p10 %6.1f | gap %5.1f dB"
          % (name, np.median(vs), np.percentile(vs, 90), np.median(bs), np.percentile(bs, 10),
             np.percentile(bs, 10) - np.percentile(vs, 90)))

print("\n2. At the defaults (Threshold -28, Range -12)")
y, r = de_ess(x)
vr = np.concatenate([r[a:b] for a, b in vowel_segs])
print("vowels: mean cut %.1f dB, full band %.2f dB (CI's figure), 4-9 kHz %.2f dB; 's' full band %.2f dB"
      % (np.mean(vr), seg_db(x, y, vowel_segs, full), seg_db(x, y, vowel_segs, hf), seg_db(x, y, burst_segs, full)))

xs = x[:int(2.5 * fs)]
ends_s = [e for e in ends if e <= len(xs)]
v_s = [(e + int(0.05 * fs), e + period - blen) for e in ends_s[:-1]]
early_s = [(e, e + int(0.15 * fs)) for e in ends_s[:-1]]
burst_s = [(e - blen, e) for e in ends_s]
onset_s = [(e - blen, e - blen + int(0.01 * fs)) for e in ends_s]

print("\n3. Each detector at the Threshold that cuts the 's' by 6 dB (4-9 kHz), Range -24")
thresholds = {}
for name, kw in detectors[:1] + detectors[3:]:
    t = thr_for_cut(xs, burst_s, kw)
    thresholds[name] = t
    y, _ = de_ess(xs, threshold=t, rng_db=-24.0, **kw)
    reach = []
    for rel in (5.0, 60.0, 200.0):
        _, r2 = de_ess(xs, threshold=t, rng_db=-24.0, release=rel, **kw)
        a = r2[ends_s[2]:ends_s[2] + period - blen]
        reach.append("%.0f" % (np.argmax(a < 1.0) / fs * 1e3) if np.any(a < 1.0) else "> 400")
    print("%-28s Threshold %6.1f | vowels 4-9 kHz %5.2f dB, first 150 ms after an 's' %5.2f dB | cut under 1 dB after the 's': Release 5 ms %s, 60 ms %s, 200 ms %s"
          % (name, t, seg_db(xs, y, v_s, hf), seg_db(xs, y, early_s, hf), *reach))


def seg_late(a, b, segs, la):
    ea = sum(np.sum(hf(a[s0:e0]) ** 2) for s0, e0 in segs)
    eb = sum(np.sum(hf(b[s0 + la:e0 + la]) ** 2) for s0, e0 in segs)
    return 10 * math.log10(eb / ea)


print("\n4. The 's' onset: the cut in its first 10 ms (the bursts start at once: a worst case)")
for name, kw in (detectors[0], detectors[3]):
    row = []
    for la_ms in (0.0, 1.0, 2.0, 5.0):
        y, _ = de_ess(xs, threshold=thresholds[name], rng_db=-24.0, lookahead_ms=la_ms, **kw)
        row.append("%5.2f" % seg_late(xs, y, onset_s, int(round(la_ms * 1e-3 * fs))))
    print("%-28s Lookahead off %s, 1 ms %s, 2 ms %s, 5 ms %s dB" % (name, *row))

print("\n5. Shelf mode's cut against a shelf, dB (digital SVF, Q 0.7071, as DeEsser.cpp)")


def shelf_response(f0, g, freqs, proper):
    G = math.tan(math.pi * f0 / fs)
    k = 1 / 0.7071
    if proper:
        # S2: an SVF high shelf (LP + sqrt(g) k BP + g HP, corner moved by g^(1/4) so its half-way
        # point in dB sits at Freq), as the bell's k is scaled.
        A = math.sqrt(g)
        G = G * math.sqrt(A)
    a1 = 1 / (1 + G * (G + k)); a2 = G * a1; a3 = G * a2
    n = 8192; y = np.zeros(n); ic1 = ic2 = 0.0
    for i in range(n):
        v = 1.0 if i == 0 else 0.0
        v3 = v - ic2; v1 = a1 * ic1 + a2 * v3; v2 = ic2 + a2 * ic1 + a3 * v3
        ic1 = 2 * v1 - ic1; ic2 = 2 * v2 - ic2
        hp = v - k * v1 - v2
        y[i] = (v2 + math.sqrt(g) * k * v1 + g * hp) if proper else v + (g - 1) * hp
    H = np.fft.rfft(y); fr = np.fft.rfftfreq(n, 1 / fs)
    return [20 * math.log10(abs(H[np.argmin(abs(fr - f))])) for f in freqs]


F = [2000, 3000, 4000, 5000, 6000, 8000, 10000, 12000, 16000]
print("%-30s" % "Hz" + " ".join("%6d" % f for f in F))
for f0, gdb in ((6200, -12), (6200, -24), (8000, -6)):
    for proper in (False, True):
        print("%-30s" % ("Freq %d, cut %d: %s" % (f0, gdb, "S2 shelf" if proper else "as built"))
              + " ".join("%6.1f" % v for v in shelf_response(f0, 10 ** (gdb / 20), F, proper)))
