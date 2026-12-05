# Soul MultiComp sound model (Phase 6 round 2, docs/research/phase6/sound/multicomp.md).
# 1. Bass ripple per band at MultiComp's defaults (Attack 10 ms, Release 120 ms, Auto release on,
#    RMS 5 ms, 2:1, knee 6 dB), and a hold scaled to the band's lower edge.
# 2. Linear phase: pre-echo when a band's gain differs from its neighbour's, today's 4095-tap
#    Kaiser low-pass at every crossover against one whose transition scales with the crossover.
# 3. Idle phase: group delay of the LR 24 all-pass sum at the default crossovers.
import numpy as np

fs = 48000.0

def coef(ms):
    s = ms * 1e-3 * fs
    return 1 - np.exp(-1 / s) if s > 0 else 1.0

def red(l, t, slope, knee):
    o = l - t; h = knee / 2
    if o <= -h: return 0.0
    if o >= h: return slope * o
    x = o + h; return slope * x * x / (2 * knee)

def run(x, thr, ratio=2, knee=6, att=10, rel=120, rms=5, hold=0.0, auto=True):
    """MultiComp's band path (MultiCompDsp.cpp compressBand, Compression.h EnvelopeFollower)."""
    slope = 1 - 1 / ratio
    a, r, rf, c = coef(att), coef(rel), coef(rel / 10), coef(rms)
    H = int(round(hold * 1e-3 * fs))
    ms = env = slow = 0.0; hc = 0
    y = np.empty_like(x)
    for i, s in enumerate(x):
        ms += c * (s * s - ms)
        t = red(10 * np.log10(max(ms, 1e-30)), thr, slope, knee)
        held = False
        if H > 0:
            if t >= env: hc = H
            elif hc > 0: hc -= 1; held = True
        if not held:
            if t > env: env += a * (t - env)
            elif auto: env += rf * (max(t, slow) - env)
            else: env += r * (t - env)
            if auto: slow += r * (t - slow)
        y[i] = s * 10 ** (-env / 20)
    return y

def thd(y, f):
    seg = y[len(y) // 2:]; S = np.abs(np.fft.rfft(seg * np.hanning(len(seg))))
    k = lambda ff: int(round(ff * len(seg) / fs))
    h = [S[k(f * m) - 3:k(f * m) + 4].max() for m in range(1, 10)]
    return 20 * np.log10(np.sqrt(sum(v * v for v in h[1:])) / h[0])

print("1. Ripple: sine 12 dB over threshold (2:1, so about 6 dB of reduction), THD of the band")
cases = [("defaults (Auto on)", {}), ("Auto off", dict(auto=False)),
         ("Auto, hold 16 ms", dict(hold=16)), ("Auto, RMS 20 ms", dict(rms=20)),
         ("Auto, edge hold", None)]
bands = [("band 1 (to 120 Hz)", (40, 50, 80), 16.0), ("band 2 (120 Hz-1.2 kHz)", (150, 250, 500), 1000 / (2 * 120))]
for name, freqs, edgeHold in bands:
    for f in freqs:
        t = np.arange(int(fs * 2)) / fs; x = 0.5 * np.sin(2 * np.pi * f * t)  # -9 dBFS rms
        row = []
        for label, kw in cases:
            kw = dict(hold=edgeHold) if kw is None else kw
            row.append(f"{label}: {thd(run(x, thr=-21, **kw), f):7.1f}")
        print(f"  {name} {f:4} Hz | " + " | ".join(row))
    print(f"  ({name}: edge hold = {edgeHold:.1f} ms)")

# Release delay on a drum hit: how late the release starts with a hold.
print("\n   Hold's cost: a 100 ms 1 kHz burst 12 dB over, then silence; gain 50 ms after the burst ends")
t = np.arange(int(fs * 0.4)) / fs; x = 0.5 * np.sin(2 * np.pi * 1000 * t) * (t < 0.1)
for h in (0, 4.2, 16):
    y = run(x + 1e-9, thr=-21, hold=h)
    i = int(0.15 * fs); ref = x[i - int(fs / 1000):i].std() if False else None
    # gain reduction read from a probe sine is simpler: run a tiny probe alongside
    probe = 1e-4 * np.sin(2 * np.pi * 3000 * t)
    yp = run(x + probe, thr=-21, hold=h) - run(x, thr=-21, hold=h)
    seg = yp[int(0.148 * fs):int(0.152 * fs)]; pr = probe[int(0.148 * fs):int(0.152 * fs)]
    print(f"   hold {h:4.1f} ms: gain {20*np.log10(np.std(seg)/np.std(pr)):6.2f} dB")

print("\n2. Linear phase pre-echo (output peak = 0 dB; pre-echo = (1 - g) L*x before the onset)")

def kaiserLow(fc, n, beta=10.06):
    m = np.arange(n) - (n - 1) / 2
    h = 2 * fc / fs * np.sinc(2 * fc / fs * m) * np.kaiser(n, beta)
    return h / h.sum()

def lengthFor(fc, fraction=0.5, beta=10.06, cap=4095):
    A = beta / 0.1102 + 8.7
    n = int(np.ceil((A - 8) / (2.285 * 2 * np.pi * fraction * fc / fs))) + 1
    n = min(cap, n | 1)
    return n

rng = np.random.default_rng(3)
def kick():
    t = np.arange(int(0.3 * fs)) / fs
    body = np.sin(2 * np.pi * (50 + 80 * np.exp(-t / 0.02)) * t) * np.exp(-t / 0.12)
    click = rng.standard_normal(len(t)) * np.exp(-t / 0.002) * 0.3
    return body + click
def hat():
    t = np.arange(int(0.15 * fs)) / fs
    n = rng.standard_normal(len(t)); n = n - np.convolve(n, np.ones(8) / 8, "same")
    return n * np.exp(-t / 0.03)

def preEcho(sig, fc, n, gainDb):
    g = 10 ** (gainDb / 20); pad = 3000
    x = np.concatenate([np.zeros(pad), sig, np.zeros(pad)])
    lx = np.convolve(x, kaiserLow(fc, n))[(n - 1) // 2:][:len(x)]  # centred (latency removed)
    y = x + (g - 1) * (lx if fc < 1000 else (x - lx))              # low band or high band at g
    peak = np.abs(y).max()
    env = np.sqrt(np.convolve(y ** 2, np.ones(48) / 48, "same"))     # 1 ms rms
    out = {}
    for lo, hi in ((1, 5), (5, 20), (20, 60)):
        w = env[pad - int(hi * fs / 1000):pad - int(lo * fs / 1000)]
        out[(lo, hi)] = 20 * np.log10(max(w.max(), 1e-12) / peak)
    above = np.where(20 * np.log10(np.maximum(env[:pad], 1e-12) / peak) > -60)[0]
    lead = (pad - above[0]) / fs * 1000 if len(above) else 0.0
    return out, lead

for label, sig, fc in (("kick, 120 Hz crossover, low band", kick(), 120.0),
                       ("hi-hat, 6 kHz crossover, high band", hat(), 6000.0),
                       ("hi-hat, 1.2 kHz crossover, high band", hat(), 1200.0)):
    for n in (4095, lengthFor(fc)):
        for gdb in (-3, -6, -10):
            o, lead = preEcho(sig, fc, n, gdb)
            print(f"  {label}, {n:4} taps, band at {gdb:3} dB: max pre-echo 1-5 ms {o[(1,5)]:6.1f} dB, "
                  f"5-20 ms {o[(5,20)]:6.1f} dB, 20-60 ms {o[(20,60)]:6.1f} dB; above -60 dB from {lead:5.1f} ms before")
print("  lengths with the transition at half the crossover:", {fc: lengthFor(fc) for fc in (120, 1200, 6000)})

print("\n3. LR 24 idle sum at 120 Hz, 1.2 kHz, 6 kHz: group delay (an all-pass per crossover)")
f = np.array([30, 50, 80, 120, 200, 500, 1200, 3000, 6000, 10000.0])
w = 2 * np.pi * f
tau = np.zeros_like(f)
for fc in (120, 1200, 6000):
    wc = 2 * np.pi * fc
    # 2nd-order Butterworth all-pass (LR 24's sum): tau = 2 * (sqrt2 wc (wc^2 + w^2)) / ((wc^2 - w^2)^2 + 2 wc^2 w^2)
    tau += 2 * np.sqrt(2) * wc * (wc ** 2 + w ** 2) / ((wc ** 2 - w ** 2) ** 2 + 2 * wc ** 2 * w ** 2)
for ff, tt in zip(f, tau):
    print(f"  {ff:7.0f} Hz: {tt*1000:6.2f} ms")

print("\n4. The 'Multiband Limiter' preset's band 1 (inf:1, knee 0, Attack 0, Release 80 ms, RMS 0, Auto on), 6 dB over")
for f in (40, 50, 80):
    t = np.arange(int(fs * 2)) / fs; x = 0.5 * np.sin(2 * np.pi * f * t)
    for label, h in (("today", 0), ("edge hold 16 ms", 16)):
        y = run(x, thr=-12, ratio=1e9, knee=0, att=0, rel=80, rms=0, hold=h)
        print(f"  {f} Hz {label:16} THD {thd(y, f):7.1f} dB")
