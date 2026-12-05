# Soul Limit sound model (Phase 6 round 2, docs/research/phase6/sound/limit.md).
# Uses round 1's line-by-line port of TruePeakLimiter's linked path (../limit-model.py), at the
# base rate with sample peaks, Limit's defaults: Clean (three boxes), Lookahead 2 ms, Release 80 ms,
# Auto release on. Adds a hold (the short sliding minimum spans window + hold, the boxes stay
# over the window), as in Signalsmith's attack-hold-release limiter.
# 1. Bass THD from the gain ripple: steady sines, and a bass line under a kick (Auto release's
#    weight falls after each kick, so the fast path rides the bass).
# 2. What a hold costs: loudness (rms) at the same ceiling on the dense test mix and a drum loop.
import importlib.util, math, os, random
import numpy as np

here = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location("lm", os.path.join(here, "..", "limit-model.py"))
lm = importlib.util.module_from_spec(spec); spec.loader.exec_module(lm)
fs = lm.RATE


class HoldLimiter(lm.Limiter):
    def __init__(self, *a, hold_ms=0.0, latched=False, **k):
        super().__init__(*a, **k)
        self.latched = latched; self.weight = 0.0
        self.hold = int(round(hold_ms * 1e-3 * fs))
        self.short = lm.SlidingMinimum(self.max_window + self.hold + 3)

    def step(self, required):
        held = self.short.push(required, self.index, self.window + self.hold)
        self.releasing = min(held, self.releasing + self.release * (1.0 - self.releasing))
        if not self.auto:
            return self.releasing
        long_held = self.long.push(required, self.index, self.long_hold)
        self.slow = min(long_held, self.slow + self.slow_release * (1.0 - self.slow))
        depth = 1.0 - held
        self.sustained += (depth - self.sustained) * self.sustain[0]
        self.recent += (depth - self.recent) * self.sustain[1]
        if self.latched:
            # Candidate fix: judge how sustained the reduction is only while it is there and not
            # falling (depth >= recent); during the release keep that judgement.
            if depth > 0.0 and depth >= self.recent:
                self.weight = min(max(self.sustained / self.recent, 0.0), 1.0)
            weight = self.weight
        else:
            weight = min(max(self.sustained / self.recent, 0.0), 1.0) if self.recent > 1e-9 else 0.0
        return self.releasing + (self.slow - self.releasing) * weight


def gains(x, shape="smooth", release=80.0, auto=True, lookahead_ms=2.0, hold_ms=0.0, latched=False):
    max_window = int(round(5e-3 * fs))
    window = max(1, int(round(lookahead_ms * 1e-3 * fs)))
    lim = HoldLimiter(max_window, window, shape, release, auto, True, hold_ms=hold_ms, latched=latched)
    y = np.empty(len(x)); applied = np.empty(len(x))
    for i, v in enumerate(x):
        y[i] = lim.process(float(v)); applied[i] = lim.last_gain
    d = lim.lookahead
    delayed = np.concatenate([np.zeros(d), x[:-d]])
    g = applied   # the gain multiplied into each delayed sample
    return y, g, d


def thd(y, f):
    seg = y[len(y) // 2:]; S = np.abs(np.fft.rfft(seg * np.hanning(len(seg))))
    k = lambda ff: int(round(ff * len(seg) / fs))
    h = [S[k(f * m) - 2:k(f * m) + 3].max() for m in range(1, 10)]
    return 20 * np.log10(np.sqrt(sum(v * v for v in h[1:])) / h[0])


cases = [("defaults", {}), ("Auto off", dict(auto=False)), ("Punchy", dict(shape="punchy")),
         ("Dense (release x0.5)", dict(release=40.0)), ("hold 12 ms", dict(hold_ms=12.0)),
         ("Auto off, hold 12 ms", dict(auto=False, hold_ms=12.0)),
         ("weight fix", dict(latched=True)), ("weight fix, hold 12 ms", dict(latched=True, hold_ms=12.0))]

print("1a. Steady sine, 10 dB of reduction: THD")
for f in (40, 55, 100):
    t = np.arange(int(fs * 1.5)) / fs; x = 10 ** (10 / 20) * np.sin(2 * np.pi * f * t)
    print(f"  {f:3} Hz | " + " | ".join(f"{n}: {thd(gains(x, **kw)[0], f):6.1f}" for n, kw in cases))

print("\n1b. Bass under a kick: 55 Hz bass (+4 dB over the ceiling) and a kick every 500 ms (+10 dB);")
print("    the bass alone through the gain the mix gets; ripple = the gain minus its one-period average")
rng = np.random.default_rng(5)
n = int(fs * 3); t = np.arange(n) / fs
bass = 10 ** (4 / 20) * np.sin(2 * np.pi * 55 * t)
kick = np.zeros(n)
for s in range(0, n, int(fs * 0.5)):
    m = min(n - s, int(0.15 * fs)); tt = np.arange(m) / fs
    kick[s:s + m] += 10 ** (10 / 20) * np.sin(2 * np.pi * (45 + 120 * np.exp(-tt / 0.015)) * tt) * np.exp(-tt / 0.05)
for name, kw in cases:
    y, g, d = gains(bass + kick, **kw)
    bd = np.concatenate([np.zeros(d), bass[:-d]])
    ma = np.convolve(g, np.ones(873) / 873, "same")   # one 55 Hz period: keeps the slow gain, drops the ripple
    res, tot = [], []
    for s in range(int(fs * 1.0), n - int(fs * 0.5), int(fs * 0.5)):
        w = slice(s + d + int(0.25 * fs), s + d + int(0.45 * fs))   # the kick's tail is gone (e^-5)
        res.append(np.mean((bd[w] * (g[w] - ma[w])) ** 2)); tot.append(np.mean((bd[w] * g[w]) ** 2))
    print(f"  {name:22} ripple products on the bass, 250-450 ms after each kick: {10*np.log10(sum(res)/sum(tot)):6.1f} dB")

print("\n2. Loudness cost at the same ceiling (output rms, dB; peaks all at the ceiling)")
mix = np.array(lm.dense_mix(int(fs * 2))) * 10 ** (12 / 20)
loop = np.zeros(int(fs * 2))
for s in range(0, len(loop), int(fs * 0.25)):
    m = min(len(loop) - s, int(0.08 * fs)); tt = np.arange(m) / fs
    loop[s:s + m] += 3 * rng.standard_normal(m) * np.exp(-tt / 0.01)
loop += np.sin(2 * np.pi * 55 * np.arange(len(loop)) / fs) * 1.2
for label, sig in (("dense mix +12 dB", mix), ("drums + bass", loop)):
    ref = None
    for name, kw in cases:
        y = gains(sig, **kw)[0]
        r = 20 * np.log10(np.sqrt(np.mean(y[int(fs * 0.5):] ** 2)))
        ref = r if ref is None else ref
        print(f"  {label:17} {name:22} rms {r:6.2f} dB ({r-ref:+.2f}), peak {20*np.log10(np.abs(y).max()):+.2f} dB")

print("\n3. Auto release after an isolated transient: a 2 ms burst 10 dB over, under a quiet pad (-20 dB)")
print("   time for the gain to come back within 1 dB and 0.1 dB; and the weight's path just after the burst")
n = int(fs * 2.0); t = np.arange(n) / fs
pad = 0.1 * np.sin(2 * np.pi * 220 * t)
burst = np.zeros(n); s0 = int(0.5 * fs); m = int(0.002 * fs)
burst[s0:s0 + m] = 10 ** (10 / 20) * np.sign(np.sin(2 * np.pi * 1000 * t[:m]))
for name, kw in (("Auto on (default)", {}), ("Auto off", dict(auto=False)), ("Auto on, Release 20 ms", dict(release=20.0)),
                 ("weight fix", dict(latched=True)), ("weight fix, hold 12 ms", dict(latched=True, hold_ms=12.0))):
    y, g, d = gains(pad + burst, **kw)
    gd = 20 * np.log10(np.maximum(g[s0 + d:], 1e-9))
    low = np.argmin(gd)
    def back(th):
        idx = np.where(gd[low:] > -th)[0]
        return (low + idx[0]) / fs * 1000 if len(idx) else float("nan")
    print(f"  {name:24} deepest {gd[low]:6.2f} dB; back within 1 dB after {back(1.0):6.1f} ms, within 0.1 dB after {back(0.1):6.1f} ms")

print("\n   Auto on (default): the gain after the burst, and the weight's two averages")
y, g, d = gains(pad + burst)
gd = 20 * np.log10(g[s0 + d:])
low = int(np.argmin(gd))
for ms in (5, 20, 50, 100, 200, 300, 350, 370, 374, 375, 376, 377, 380):
    print(f"   {ms:4} ms after the deepest point: {gd[low + int(ms * fs / 1000)]:7.3f} dB")
# the weight: recent falls under 1e-9 (the code's floor) long after sustained, so the weight is 1
# until then and drops to 0 in one sample
c0, c1 = 1 - math.exp(-1 / (0.3 * fs)), 1 - math.exp(-1 / (0.02 * fs))
depth0 = 1 - 10 ** (-10 / 20)
k = math.log(1e-9 / depth0) / math.log(1 - c1)
print(f"   recent (20 ms) falls from {depth0:.3f} under 1e-9 after {k / fs * 1000:.0f} ms; until then sustained/recent > 1, weight 1 (slow path)")

print("\n   The same with the weight fix: largest gain step in 1 ms after the burst")
for name, kw in (("Auto on (default)", {}), ("weight fix", dict(latched=True))):
    y, g, d = gains(pad + burst, **kw)
    gd = 20 * np.log10(g[s0 + d:s0 + d + int(fs)])
    step = np.max(gd[48:] - gd[:-48])
    print(f"   {name:20} largest rise in 1 ms: {step:5.2f} dB")
