# Soul FIR sound model (Phase 6 round 2, docs/research/phase6/sound/fir.md). numpy only.
# A port of SpectralEngine::computeMasks and computeResonance on the engine's framing
# (sqrt-Hann both ways, hop N/4, levels calibrated so a sine reads its amplitude), mono.
# 1. Subtract: residual noise and musical noise at the defaults, against a slower decision-directed
#    weight; a tone's loss and its onset.
# 2. Gate: noise under Threshold, how often bins blip open; with hysteresis, a smoothed detector,
#    and a summed detector.
# 3. Compressor: per-bin gain jitter on noise at Threshold; with a summed detector and a knee.
# 4. Resonance: a resonance's onset and hold against the 80 ms detector; broadband noise loss
#    with faster detectors.
# 5. EQ mode: how a drawn curve is realised (narrow cuts, steep edges) at 1024 and 4096.
import numpy as np

fs = 48000.0
rng = np.random.default_rng(11)

def tc(ms, rate):                       # fancy::dsp::timeCoefficient
    s = ms * 1e-3 * rate
    return 1 - np.exp(-1 / s) if s > 0 else 1.0

class Frames:
    def __init__(self, n):
        self.n = n; self.hop = n // 4
        self.w = np.sqrt(0.5 - 0.5 * np.cos(2 * np.pi * np.arange(n) / n))
        self.levelScale = 2.0 / self.w.sum()
        self.powerScale = 1.0 / np.sum(self.w ** 2)
        self.bins = n // 2 + 1
        self.hz = np.arange(self.bins) * fs / n
    def analyse(self, x):
        starts = range(0, len(x) - self.n, self.hop)
        return np.array([np.fft.rfft(self.w * x[s:s + self.n]) for s in starts])
    def synthesise(self, X, length):
        y = np.zeros(length)
        for i, row in enumerate(X):
            s = i * self.hop
            y[s:s + self.n] += self.w * np.fft.irfft(row, self.n)
        return y / 2.0                  # sqrt-Hann squared sums to 2 at hop N/4

def white(seconds, rms):
    return rms * rng.standard_normal(int(seconds * fs))

def pink(seconds, rms):
    n = int(seconds * fs); m = 1 << int(np.ceil(np.log2(n)))
    spec = (rng.standard_normal(m // 2 + 1) + 1j * rng.standard_normal(m // 2 + 1)) / np.sqrt(np.maximum(np.arange(m // 2 + 1), 1))
    spec[0] = 0; x = np.fft.irfft(spec, m)[:n]
    return x * rms / np.sqrt(np.mean(x ** 2))

def loudest(P, reach=2):
    out = P.copy()
    for d in range(1, reach + 1):
        out[:, d:] = np.maximum(out[:, d:], P[:, :-d]); out[:, :-d] = np.maximum(out[:, :-d], P[:, d:])
    return out

def summed(P, reach=2):
    out = P.copy()
    for d in range(1, reach + 1):
        out[:, d:] += P[:, :-d]; out[:, :-d] += P[:, d:]
    return out

def sum_calibration(fr, reach=2):
    # a proposed detector: a sine on a bin and one half-way, averaged, so the +/-reach sum reads its power
    tot = 0.0; k0 = fr.n // 8
    for off in (0.0, 0.5):
        X = np.fft.rfft(fr.w * np.cos(2 * np.pi * (k0 + off) * np.arange(fr.n) / fr.n))
        tot += 0.5 * np.sum(np.abs(X[k0 - reach:k0 + reach + 1]) ** 2) * fr.levelScale ** 2
    return 0.5 / tot                    # a unit sine's power is 0.5

def db(p): return 10 * np.log10(np.maximum(p, 1e-20))

# ---------------------------------------------------------------- 1. Subtract
print("1. Subtract (4096, Reduction -18 dB, Smoothing 35 %, Release 80 ms), white noise with its true profile")
fr = Frames(4096); hopRate = fs / fr.hop

def subtract(X, noisePower, smoothing=0.35, reduction=-18.0, release_ms=80.0, tau_ms=None):
    halfWidth = min(32, int(round(smoothing * 100.0 / (fs / fr.n))))
    if tau_ms is None:
        tau_ms = 10 + 190 * smoothing
    dd = np.exp(-(fr.hop / fs) / (0.001 * tau_ms))
    rel = tc(release_ms, hopRate); floor = 10 ** (reduction / 20)
    P = np.abs(X) ** 2 * fr.powerScale
    gain = np.ones(fr.bins); prior_snr = np.zeros(fr.bins); G = np.empty(P.shape)
    c = np.cumsum(np.pad(P, ((0, 0), (1, 0))), axis=1)
    k = np.arange(fr.bins); lo = np.maximum(0, k - halfWidth); hi = np.minimum(fr.bins - 1, k + halfWidth)
    S = (c[:, hi + 1] - c[:, lo]) / (hi - lo + 1)
    for t in range(len(P)):
        post = S[t] / noisePower
        prior = dd * gain * gain * prior_snr + (1 - dd) * np.maximum(post - 1, 0)
        prior_snr = post
        v = np.maximum(floor, prior / (1 + prior))
        down = v < gain; v[down] = gain[down] + (v[down] - gain[down]) * rel
        gain = v; G[t] = v
    return G, dd

x = white(8, 10 ** (-40 / 20))
X = fr.analyse(x)
noisePower = 10 ** (-40 / 10)          # white noise: its power per bin / window energy is sigma^2
variants = [("today (76.5 ms)", None), ("150 ms", 150.0), ("300 ms", 300.0), ("800 ms", 800.0)]
for label, tau in variants:
    G, used = subtract(X, noisePower, tau_ms=tau)
    Y = X * G; P = np.abs(Y[20:]) ** 2
    gdb = 20 * np.log10(G[20:])
    open_ = gdb > -18 + 10                 # a bin more than 10 dB over the floor: a "chirp"
    # musical noise: the residual's log-power variance per bin over time (white noise alone: 31 dB^2)
    var = np.mean(np.var(db(P), axis=0))
    # isolated open bins: open in this frame, closed in both neighbours in time
    iso = open_[1:-1] & ~open_[:-2] & ~open_[2:]
    # and after Reduce artifacts (on by default), which smooths the mask across bins
    Gs = G.copy(); Gs[:, 1:-1] = 0.25 * G[:, :-2] + 0.5 * G[:, 1:-1] + 0.25 * G[:, 2:]
    os_ = 20 * np.log10(Gs[20:]) > -18 + 10
    isos = os_[1:-1] & ~os_[:-2] & ~os_[2:]
    Ps = np.abs(X[20:] * Gs[20:]) ** 2
    print(f"   {label:22s} (weight {used:.3f}): residual {db(np.mean(P)) - db(np.mean(np.abs(X[20:]) ** 2)):6.2f} dB, "
          f"log variance {var:5.1f} dB^2, bins >10 dB over the floor {100 * open_.mean():5.2f} %, "
          f"isolated chirps {iso.sum() / (len(G) - 22) * hopRate:7.1f} per second; after Reduce artifacts "
          f"{db(np.mean(Ps)) - db(np.mean(np.abs(X[20:]) ** 2)):6.2f} dB and {isos.sum() / (len(G) - 22) * hopRate:5.1f} per second")
t = np.arange(int(8 * fs)) / fs
kb = int(round(1000 * fr.n / fs)); fb = kb * fs / fr.n
print("   a 1 kHz tone from 3 to 4 s in the same noise (-40 dB rms); the tone's gain, steady, and ms after its onset to come within 1 dB of that")
for amp_db in (-50.0, -56.0, -60.0):
    burst = np.where((t > 3.0) & (t < 4.0), 10 ** (amp_db / 20), 0.0) * np.sin(2 * np.pi * fb * t)
    Xb = fr.analyse(x + burst)
    for label, tau in variants:
        G, used = subtract(Xb, noisePower, tau_ms=tau)
        centres = (np.arange(len(G)) * fr.hop + fr.n) / fs
        on = np.nonzero(centres > 3.0)[0][0]
        gk = 20 * np.log10(G[:, kb])
        steady = gk[on + 15:on + 40].mean()
        within = np.nonzero(gk[on:] > steady - 1)[0]
        print(f"   tone {amp_db:5.0f} dBFS, {label:16s}: steady {steady:6.2f} dB, within 1 dB after {within[0] * fr.hop / fs * 1000:5.1f} ms")
print("   the same noise at 1024 points (hop 5.3 ms):")
fr4096 = fr; fr = Frames(1024); X1 = fr.analyse(x)
for label, tau in variants:
    G, used = subtract(X1, noisePower, tau_ms=tau)
    Y = X1 * G; P = np.abs(Y[40:]) ** 2
    open_ = 20 * np.log10(G[40:]) > -8
    iso = open_[1:-1] & ~open_[:-2] & ~open_[2:]
    print(f"   {label:22s} (weight {used:.3f}): residual {db(np.mean(P)) - db(np.mean(np.abs(X1[40:]) ** 2)):6.2f} dB, "
          f"bins >10 dB over the floor {100 * open_.mean():5.2f} %, isolated chirps {iso.sum() / (len(G) - 42) * (fs / fr.hop):7.1f} per second")
fr = fr4096

# ---------------------------------------------------------------- 2. Gate
print("\n2. Gate (4096, Floor -40, Attack 1, Release 80), white noise under Threshold")
calSum = sum_calibration(fr)
Pw = np.abs(X) ** 2 * fr.levelScale ** 2
print("   (Threshold set over each detector's own median reading of the noise; a sine-calibrated sum reads steady")
print("   noise about 2.8 dB higher than today's loudest bin, which reads it 2.8 dB over its mean bin level)")
for under in (3.0, 6.0, 10.0):
    att, rel = tc(1, hopRate), tc(80, hopRate); floor = 10 ** (-40 / 20)
    def run(level, hyst=0.0):
        thr = np.median(level) + under
        g = np.ones(fr.bins) * floor; opened = np.zeros(fr.bins, bool); out = np.empty(level.shape)
        for i, row in enumerate(level):
            opened = np.where(opened, row >= thr - hyst, row >= thr)
            target = np.where(opened, 1.0, floor)
            g = g + (target - g) * np.where(target > g, att, rel); out[i] = g
        return out
    rows = []
    det_max = db(loudest(Pw))
    sm = loudest(Pw).copy()
    a20 = tc(20, hopRate)
    for i in range(1, len(sm)): sm[i] = sm[i - 1] + (sm[i] - sm[i - 1]) * a20
    det_sum = db(summed(Pw) * calSum) + 3.0103
    for label, lev, h in (("today (loudest of 5 bins)", det_max, 0.0), ("hysteresis 3 dB", det_max, 3.0),
                          ("detector smoothed 20 ms", db(sm), 0.0), ("summed 5 bins (sine-calibrated)", det_sum, 0.0),
                          ("summed + hysteresis 3 dB", det_sum, 3.0)):
        G = run(lev, h)[20:]
        openf = (G > 10 ** (-20 / 20))
        blips = (openf[1:] & ~openf[:-1]).sum() / G.shape[1] / (len(G) / hopRate)
        lvl = db(np.mean(Pw[20:] * G ** 2)) - db(np.mean(Pw[20:]))
        rows.append(f"{label}: open {100 * openf.mean():5.2f} %, {blips:5.2f} openings per bin per s, level {lvl:6.1f} dB")
    print(f"   Threshold {under:.0f} dB over the detector's median reading:")
    for r in rows: print("     " + r)

# ---------------------------------------------------------------- 3. Compressor
print("\n3. Compressor (4096, 2:1, Attack 5, Release 80, no knee), pink noise, Threshold at the median bin level of 2-4 kHz")
xp = pink(8, 10 ** (-18 / 20)); Xp = fr.analyse(xp); Pp = np.abs(Xp) ** 2 * fr.levelScale ** 2
band = (fr.hz > 2000) & (fr.hz < 4000)
att, rel = tc(5, hopRate), tc(80, hopRate)
def compress(level, thr, knee=0.0, slope=0.5):
    env = np.zeros(fr.bins); out = np.empty(level.shape)
    for i, row in enumerate(level):
        over = row - thr
        if knee <= 0: target = np.where(over > 0, slope * over, 0.0)
        else:
            h = knee / 2
            target = np.where(over <= -h, 0.0, np.where(over >= h, slope * over, slope * (over + h) ** 2 / (2 * knee)))
        env = env + (target - env) * np.where(target > env, att, rel); out[i] = env
    return out
for label, lev, knee in (("today (loudest of 5, hard knee)", db(loudest(Pp)), 0.0),
                         ("loudest of 5, 6 dB knee", db(loudest(Pp)), 6.0),
                         ("summed 5 bins, hard knee", db(summed(Pp) * calSum) + 3.0103, 0.0),
                         ("summed 5 bins, 6 dB knee", db(summed(Pp) * calSum) + 3.0103, 6.0)):
    thr = np.median(lev[:, band])
    E = compress(lev, thr, knee)[20:, band]
    g = 10 ** (-E / 20)
    fl = np.mean((g - g.mean(axis=0)) ** 2) / np.mean(g.mean(axis=0) ** 2)
    print(f"   {label:34s}: mean cut {E.mean():5.2f} dB, per-bin swing {E.std(axis=0).mean():4.2f} dB, random part {10 * np.log10(fl):6.1f} dB under the signal")
def smooth(P, ms):
    a = tc(ms, hopRate); out = P.copy()
    for i in range(1, len(out)): out[i] = out[i - 1] + (out[i] - out[i - 1]) * a
    return out
for ms in (20.0, 40.0):
    lev = db(smooth(loudest(Pp), ms)); thr = np.median(lev[:, band])
    E = compress(lev, thr)[20:, band]; g = 10 ** (-E / 20)
    fl = np.mean((g - g.mean(axis=0)) ** 2) / np.mean(g.mean(axis=0) ** 2)
    print(f"   {'loudest of 5, power smoothed ' + str(int(ms)) + ' ms':34s}: mean cut {E.mean():5.2f} dB, per-bin swing {E.std(axis=0).mean():4.2f} dB, random part {10 * np.log10(fl):6.1f} dB under the signal")
# a sine reads its level the same way in both detectors
for off in (0.0, 0.5):
    s = np.cos(2 * np.pi * (300 + off) * np.arange(fr.n) / fr.n); S = np.fft.rfft(fr.w * s)
    P1 = (np.abs(S) ** 2 * fr.levelScale ** 2)[None, :]
    print(f"   unit sine {'on a bin' if off == 0 else 'half-way'}: loudest {db(loudest(P1))[0, 300]:6.2f} dB, summed {db(summed(P1) * calSum)[0, 300] + 3.0103:6.2f} dB (it should read 0 dB)")

# a vocal-like harmonic with vibrato: 1 kHz, +/-30 Hz at 5.5 Hz (about +/-50 cents), -20 dBFS
print("   a 1 kHz tone at -20 dBFS with +/-30 Hz vibrato at 5.5 Hz (+/-2.6 bins), alone:")
tv = np.arange(int(4 * fs)) / fs
xv = 0.1 * np.sin(2 * np.pi * np.cumsum(1000 + 30 * np.sin(2 * np.pi * 5.5 * tv)) / fs)
Pv = np.abs(fr.analyse(xv)) ** 2 * fr.levelScale ** 2
for label, lev in (("loudest of 5 (today)", db(loudest(Pv))), ("summed 5, sine-calibrated", db(summed(Pv) * calSum) + 3.0103)):
    peak = lev[20:].max(axis=1)
    E = compress(lev, -26.0, slope=0.75)[20:]          # 4:1, Threshold 6 dB under the tone
    cut = E[np.arange(len(E)), np.argmax(lev[20:], axis=1)]
    gopen = []
    for i, row in enumerate(lev[20:]):
        k = np.argmax(row); gopen.append(row[k] >= -21.0)  # Gate, Threshold 1 dB under the tone
    gopen = np.array(gopen)
    print(f"     {label:26s}: the tone reads {peak.min():6.2f} to {peak.max():6.2f} dB; Compressor 4:1 at -26 dB: cut {cut.min():5.2f} to {cut.max():5.2f} dB; "
          f"Gate at -21 dB: shut in {100 * (1 - gopen.mean()):4.1f} % of frames")

# ---------------------------------------------------------------- 4. Resonance
print("\n4. Resonance (4096, Depth 6, Sharpness 50 %, Attack 5, Release 80, Range 100 Hz-20 kHz)")
def resonance(Pw, det_ms=80.0, reach_bins=1, depth=6.0, sharp=0.5, att_ms=5.0, rel_ms=80.0, rise_ms=None):
    octaves = 2.0 * (1 / 3 / 2.0) ** sharp; factor = 2 ** (octaves / 2) - 1; bw = fs / fr.n
    k = np.arange(fr.bins)
    half = np.maximum(6, np.round(fr.hz * factor / bw).astype(int))
    lo = np.maximum(0, k - half); hi = np.minimum(fr.bins - 1, k + half)
    hzc = np.maximum(fr.hz, 1.0)
    outside = np.maximum(np.log2(100 / hzc), np.log2(hzc / 20000)); weight = np.clip(1 - 2 * outside, 0, 1)
    det = tc(det_ms, hopRate); detUp = tc(rise_ms, hopRate) if rise_ms else det
    att, rel = tc(att_ms, hopRate), tc(rel_ms, hopRate)
    state = None; red = np.zeros(fr.bins); out = np.empty(Pw.shape)
    leftEnd = k - 3; rightStart = k + 3
    lc = leftEnd - lo + 1; rc = hi - rightStart + 1
    for t, row in enumerate(Pw):
        r = row.copy()
        acc = r.copy()
        for d in range(1, reach_bins + 1):
            acc[d:] += r[:-d]; acc[:-d] += r[d:]
        reach = acc / (2 * reach_bins + 1)
        if state is None: state = reach.copy()
        else: state = state + (reach - state) * np.where(reach > state, detUp, det)
        level = db(state); clipped = level.copy()
        for _ in range(3):
            pre = np.concatenate([[0.0], np.cumsum(clipped)])
            envL = np.where(lc > 0, (pre[np.clip(leftEnd + 1, 0, fr.bins)] - pre[lo]) / np.maximum(lc, 1), -np.inf)
            envR = np.where(rc > 0, (pre[hi + 1] - pre[np.clip(rightStart, 0, fr.bins)]) / np.maximum(rc, 1), -np.inf)
            env = np.maximum(envL, envR); env = np.where(np.isfinite(env), env, level)
            clipped = np.minimum(level, env + 4.0)
        target = np.clip(level - env - 4.0, 0, depth) * weight
        red = red + (target - red) * np.where(target > red, att, rel); out[t] = red
    return out

T = 6.0
xr = pink(T, 10 ** (-24 / 20)); tt = np.arange(len(xr)) / fs
Pn = fr.analyse(xr); Pn = np.abs(Pn) ** 2 * fr.levelScale ** 2
k3 = int(round(3000 * fr.n / fs)); f3 = k3 * fs / fr.n
# the tone's level: 12 dB over the noise's mean bin level round 3 kHz
noiseLevel = db(np.mean(Pn[:, k3 - 20:k3 + 20]))
amp = np.sqrt(2 * 10 ** ((noiseLevel + 12) / 10))
tone = np.where((tt > 2.0) & (tt < 2.5), amp, 0.0) * np.sin(2 * np.pi * f3 * tt)
Pr = fr.analyse(xr + tone); Pr = np.abs(Pr) ** 2 * fr.levelScale ** 2
centres = (np.arange(len(Pr)) * fr.hop + fr.n / 2) / fs
on = np.nonzero(centres > 2.0)[0][0]; off = np.nonzero(centres > 2.5)[0][0]
print("   a 3 kHz tone 12 dB over the noise round it, on for 500 ms: ms after the onset to reach 3 and 5 dB of cut;")
print("   ms after it stops until the cut is under 1 dB")
for label, kw in (("today: 80 ms detector, +/-1 bin", {}), ("40 ms, +/-1 bin", dict(det_ms=40)), ("20 ms, +/-1 bin", dict(det_ms=20)),
                  ("rise 20 ms, fall 80 ms, +/-1 bin", dict(rise_ms=20)), ("rise 20 ms, fall 40 ms, +/-1 bin", dict(rise_ms=20, det_ms=40))):
    R = resonance(Pr, **kw)[:, k3]
    def first(cond, start):
        idx = np.nonzero(cond[start:])[0]
        return (idx[0] * fr.hop / fs * 1000) if len(idx) else float("nan")
    r3 = first(R >= 3, on); r5 = first(R >= 5, on); end = first(R < 1, off); steady = R[off - 3:off].mean()
    Rn = resonance(Pn, **kw)[20:]
    loss = []
    for lo_, hi_ in ((125, 250), (250, 500), (500, 1000), (1000, 2000), (2000, 4000), (4000, 8000), (8000, 16000)):
        m = (fr.hz >= lo_) & (fr.hz < hi_)
        g = 10 ** (-Rn[:, m] / 10); loss.append(10 * np.log10(np.sum(Pn[20:, m] * g) / np.sum(Pn[20:, m])))
    print(f"   {label:32s}: steady {steady:4.2f} dB; 3 dB at {r3:5.1f} ms, 5 dB at {r5:5.1f} ms, under 1 dB {end:5.1f} ms after; "
          f"pink noise alone, worst octave 125 Hz-16 kHz {min(loss):6.2f} dB")

print("   the brief's broadband test at its hardest (Depth 24 dB), worst octave 125 Hz-16 kHz, white / pink:")
xw = white(T, 10 ** (-24 / 20)); Pw2 = np.abs(fr.analyse(xw)) ** 2 * fr.levelScale ** 2
for label, kw in (("today: 80 ms", {}), ("40 ms", dict(det_ms=40)), ("rise 20 ms, fall 40 ms", dict(rise_ms=20, det_ms=40))):
    worst = []
    for sharp in (0.0, 0.5, 1.0):
        for P0 in (Pw2, Pn):
            Rn = resonance(P0, depth=24.0, sharp=sharp, **kw)[20:]
            for lo_, hi_ in ((125, 250), (250, 500), (500, 1000), (1000, 2000), (2000, 4000), (4000, 8000), (8000, 16000)):
                m = (fr.hz >= lo_) & (fr.hz < hi_)
                worst.append(10 * np.log10(np.sum(P0[20:, m] * 10 ** (-Rn[:, m] / 10)) / np.sum(P0[20:, m])))
    print(f"   {label:24s}: worst octave over Sharpness 0, 50, 100 % {min(worst):6.2f} dB")

# ---------------------------------------------------------------- 5. EQ mode
print("\n5. EQ mode: a drawn curve as the engine applies it (per-bin gain, Reduce artifacts on), white noise in")
def eq_mode(n, curve_db, reduce=True, seconds=6):
    f = Frames(n)
    g = 10 ** (curve_db(np.maximum(f.hz, 20.0)) / 20)
    if reduce:
        s = g.copy(); g[1:-1] = 0.25 * s[:-2] + 0.5 * s[1:-1] + 0.25 * s[2:]
    xx = white(seconds, 0.1); Xx = f.analyse(xx)
    y = f.synthesise(Xx * g, len(xx))
    a, b = n, len(xx) - 2 * n
    # realised response: cross-spectrum of output against input (this offline synthesis has no delay)
    xi = xx[a:b]; yo = y[a:b]
    L = 1 << 16; seg = (len(xi) // L)
    H = np.zeros(L // 2 + 1, complex); Pxx = np.zeros(L // 2 + 1)
    for i in range(seg):
        wi = np.hanning(L); xa = np.fft.rfft(wi * xi[i * L:(i + 1) * L]); ya = np.fft.rfft(wi * yo[i * L:(i + 1) * L])
        H += ya * np.conj(xa); Pxx += np.abs(xa) ** 2
    H /= Pxx; fh = np.fft.rfftfreq(L, 1 / fs)
    # the part of the output the realised linear response can't explain (time aliasing)
    ylin = np.fft.irfft(np.fft.rfft(xi, len(xi)) * np.interp(np.fft.rfftfreq(len(xi), 1 / fs), fh, H), len(xi))
    err = 10 * np.log10(np.mean((yo - ylin) ** 2) / np.mean(yo ** 2))
    return fh, H, err

def notch(f0, depth=-12.0, width_oct=1 / 6):
    return lambda hz: depth * np.exp(-0.5 * (np.log2(hz / f0) / (width_oct / 2.355)) ** 2)
for f0 in (60.0, 120.0, 1000.0):
    for n in (1024, 4096, 16384):
        fh, H, err = eq_mode(n, notch(f0))
        i = np.argmin(np.abs(fh - f0))
        print(f"   -12 dB cut 1/6 octave wide at {f0:5.0f} Hz, {n:5d}: realised {20 * np.log10(np.abs(H[i])):6.2f} dB at {f0:.0f} Hz; unexplained part {err:6.1f} dB")
for f0 in (60.0, 120.0):
    fh, H, err = eq_mode(4096, notch(f0), reduce=False)
    i = np.argmin(np.abs(fh - f0))
    print(f"   the same at {f0:5.0f} Hz, 4096, Reduce artifacts off: realised {20 * np.log10(np.abs(H[i])):6.2f} dB")
def step(f0, drop=-60.0, width_oct=1 / 12):
    return lambda hz: drop * np.clip(np.log2(hz / f0) / width_oct + 0.5, 0, 1)
for reduce in (True, False):
    fh, H, err = eq_mode(4096, step(2000.0), reduce=reduce)
    i = np.argmin(np.abs(fh - 2400)); j = np.argmin(np.abs(fh - 4000))
    print(f"   a -60 dB drop over 1/12 octave at 2 kHz (a drawn brickwall), 4096, Reduce artifacts {'on ' if reduce else 'off'}: "
          f"{20 * np.log10(np.abs(H[i])):6.1f} dB at 2.4 kHz, {20 * np.log10(np.abs(H[j])):6.1f} at 4 kHz; unexplained part {err:6.1f} dB")
