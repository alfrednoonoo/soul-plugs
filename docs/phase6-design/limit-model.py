# Soul Limit design model (docs/phase6-design/limit.md). Run: python limit-model.py
# Reuses round 2's model (docs/research/phase6/sound/limit-sound-model.py: round 1's port of TruePeakLimiter's
# linked path, Limit's defaults, with a hold and the latched weight) and adds S2's crest weight.
# Part 1, Auto release, S1 to S3 and S5, against today:
#   a. an isolated 2 ms burst 10 dB over a quiet pad: when the gain is back within 1 dB, and the largest
#      rise in 1 ms (a click);
#   b. loudness (rms) at the same ceiling: drums and bass, against Auto off; the dense mix, against today;
#   c. THD of a 55 Hz sine at 10 dB of reduction.
#   S2's weight: crest = peak envelope (instant up, 300 ms down) over the 300 ms RMS of the limiter's input,
#   in dB; weight = clamp((14 - crest) / 8, 0, 1), so 6 dB or less is sustained (slow release) and 14 dB or
#   more a transient (fast). Judged, as S1, only while the reduction is there and not falling, and kept
#   through the release.
# Part 2, S6: the clipper's shape. The knee from 6 dB under the ceiling (today) to the ceiling (a hard clip):
#   THD of a 1 kHz sine 3 dB over the clip, and its peak, at Shape 0, 50 and 100 %.
# Part 3, LIMIT-10: two bands (a kick in band 1, a pad in band 2), 6 dB over the ceiling together. Today each
#   band is limited 3 dB under the ceiling on its own, then the full band; coupled, the cut the full band
#   needs is taken from the biggest band first (water-filling on the bands' magnitudes). The pad band's
#   mean reduction, and the output's peak.
import contextlib, importlib.util, io, math, os
import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location("lsm", os.path.join(HERE, "..", "research", "phase6", "sound", "limit-sound-model.py"))
lsm = importlib.util.module_from_spec(spec)
with contextlib.redirect_stdout(io.StringIO()):
    spec.loader.exec_module(lsm)
lm = lsm.lm
fs = lsm.fs


class DesignLimiter(lsm.HoldLimiter):
    def __init__(self, *a, crest=False, release_floor_ms=0.0, **k):
        super().__init__(*a, **k)
        self.crest = crest
        if release_floor_ms > 0:
            self.release = min(self.release, 1.0 - math.exp(-1.0 / (release_floor_ms / 1000.0 * fs)))
        self.ms = 1e-12; self.pk = 1e-6
        self.c300 = 1.0 - math.exp(-1.0 / (0.3 * fs))
        self.x_now = 0.0

    def process(self, x):
        self.x_now = x
        self.ms += self.c300 * (x * x - self.ms)
        self.pk = max(abs(x), self.pk + self.c300 * (abs(x) - self.pk))
        return super().process(x)

    def step(self, required):
        if not self.crest:
            return super().step(required)
        held = self.short.push(required, self.index, self.window + self.hold)
        self.releasing = min(held, self.releasing + self.release * (1.0 - self.releasing))
        if not self.auto:
            return self.releasing
        long_held = self.long.push(required, self.index, self.long_hold)
        self.slow = min(long_held, self.slow + self.slow_release * (1.0 - self.slow))
        depth = 1.0 - held
        self.recent += (depth - self.recent) * self.sustain[1]
        if depth > 0.0 and depth >= self.recent:
            crest = 20 * math.log10(self.pk / math.sqrt(self.ms))
            self.weight = min(max((14.0 - crest) / 8.0, 0.0), 1.0)
        return self.releasing + (self.slow - self.releasing) * self.weight


def gains(x, release=80.0, auto=True, hold_ms=0.0, latched=False, crest=False, release_floor_ms=0.0):
    max_window = int(round(5e-3 * fs)); window = int(round(2e-3 * fs))
    lim = DesignLimiter(max_window, window, "smooth", release, auto, True, hold_ms=hold_ms, latched=latched,
                        crest=crest, release_floor_ms=release_floor_ms)
    y = np.empty(len(x)); g = np.empty(len(x))
    for i, v in enumerate(x):
        y[i] = lim.process(float(v)); g[i] = lim.last_gain
    return y, g, lim.lookahead


CASES = [("today", {}), ("Auto off", dict(auto=False)), ("S1", dict(latched=True)),
         ("S1 + S3", dict(latched=True, hold_ms=12.0)), ("S1 + S2 + S3", dict(crest=True, hold_ms=12.0)),
         ("Auto off + S3", dict(auto=False, hold_ms=12.0)),
         ("Safe (S2, hold 25, release >= 200)", dict(crest=True, hold_ms=25.0, release_floor_ms=200.0))]


def part1():
    print("Part 1. Auto release (Clean, Lookahead 2 ms, Release 80 ms)")
    n = int(fs * 2.0); t = np.arange(n) / fs
    pad = 0.1 * np.sin(2 * np.pi * 220 * t)
    burst = np.zeros(n); s0 = int(0.5 * fs); m = int(0.002 * fs)
    burst[s0:s0 + m] = 10 ** 0.5 * np.sign(np.sin(2 * np.pi * 1000 * t[:m]))
    rng = np.random.default_rng(5)
    loop = np.zeros(int(fs * 2))
    for s in range(0, len(loop), int(fs * 0.25)):
        mm = min(len(loop) - s, int(0.08 * fs)); tt = np.arange(mm) / fs
        loop[s:s + mm] += 3 * rng.standard_normal(mm) * np.exp(-tt / 0.01)
    loop += np.sin(2 * np.pi * 55 * np.arange(len(loop)) / fs) * 1.2
    mix = np.array(lm.dense_mix(int(fs * 2))) * 10 ** (12 / 20)
    sine = 10 ** 0.5 * np.sin(2 * np.pi * 55 * np.arange(int(fs * 2)) / fs)
    rms = lambda y: 20 * np.log10(np.sqrt(np.mean(y[int(fs * 0.5):] ** 2)))
    ref_loop = rms(gains(loop, auto=False)[0]); ref_mix = rms(gains(mix)[0])
    print("  case                                 back to 1 dB  rise in 1 ms   drums+bass vs Auto off   dense mix vs today   55 Hz THD")
    for name, kw in CASES:
        y, g, d = gains(pad + burst, **kw)
        gd = 20 * np.log10(np.maximum(g[s0 + d:], 1e-9)); low = int(np.argmin(gd))
        idx = np.where(gd[low:] > -1.0)[0]
        back = (low + idx[0]) / fs * 1000 if len(idx) else float("nan")
        seg = gd[: int(fs)]
        rise = np.max(seg[48:] - seg[:-48])
        print(f"  {name:36s} {back:8.0f} ms {rise:9.2f} dB {rms(gains(loop, **kw)[0]) - ref_loop:+14.2f} dB {rms(gains(mix, **kw)[0]) - ref_mix:+16.2f} dB"
              f" {lsm.thd(gains(sine, **kw)[0], 55):10.1f} dB")


def soft_clip(x, ceiling, shape):
    knee = ceiling * 10 ** (-6.0 * (1.0 - shape) / 20)
    a = abs(x)
    if a <= knee or shape >= 1.0:
        return math.copysign(min(a, ceiling), x)
    span = 2.0 * (ceiling - knee)
    y = a - (a - knee) ** 2 / (2.0 * span) if a < knee + span else ceiling
    return math.copysign(y, x)


def part2():
    print("\nPart 2. S6: clipper shape, a 1 kHz sine 3 dB over the clip (4x oversampled in Limit; here the curve alone)")
    n = 4800; x = 10 ** (3 / 20) * np.sin(2 * np.pi * 10 * np.arange(n) / n)
    for shape in (0.0, 0.5, 1.0):
        y = np.array([soft_clip(v, 1.0, shape) for v in x])
        S = np.abs(np.fft.rfft(y)); h = math.sqrt(sum(S[10 * k] ** 2 for k in range(2, 40)))
        print(f"  Shape {shape * 100:3.0f} %: knee at {-6 * (1 - shape):5.1f} dB, THD {20 * math.log10(h / S[10]):6.1f} dB, peak {20 * math.log10(np.max(np.abs(y))):5.2f} dB")


def part3():
    print("\nPart 3. LIMIT-10: a kick (band 1) and a pad (band 2), together 6 dB over the ceiling")
    n = int(fs * 2); t = np.arange(n) / fs
    kick = np.zeros(n)
    for s in range(0, n, int(fs * 0.5)):
        mm = min(n - s, int(0.15 * fs)); tt = np.arange(mm) / fs
        kick[s:s + mm] = 1.2 * np.sin(2 * np.pi * 55 * tt) * np.exp(-tt / 0.05)
    pad = 0.8 * np.sin(2 * np.pi * 880 * t) * (1 + 0.0 * np.sin(2 * np.pi * 0.5 * t))
    ceiling = 1.0
    def smooth_gain(req, rel_ms=80.0, window=96):
        out = np.empty_like(req); g = 1.0; r = 1 - math.exp(-1 / (rel_ms / 1000 * fs))
        from collections import deque
        q = deque()
        for i, v in enumerate(req):            # the minimum over the next `window` samples (lookahead), then release
            q.append(v)
            if len(q) > window: q.popleft()
            g = min(min(q), g + r * (1 - g)); out[i] = g
        return out
    # today: each band on its own 3 dB under the ceiling, then the full band
    th = ceiling * 10 ** (-3 / 20)
    g1 = smooth_gain(np.minimum(1, th / np.maximum(np.abs(kick), 1e-9)))
    g2 = smooth_gain(np.minimum(1, th / np.maximum(np.abs(pad), 1e-9)))
    s = g1 * kick + g2 * pad
    gf = smooth_gain(np.minimum(1, ceiling / np.maximum(np.abs(s), 1e-9)))
    out_today = gf * s
    # coupled: the cut the full band needs, taken from the biggest band first
    a, b = np.abs(kick), np.abs(pad); tot = a + b; full = np.abs(kick + pad)
    need = np.minimum(1, ceiling / np.maximum(full, 1e-9))      # the full band's required gain
    allow = tot * need                                          # the magnitude the bands may keep together
    T = np.empty(n)
    for i in range(n):                                          # water-filling: min(a, T) + min(b, T) = allow
        lo_, hi_ = sorted((a[i], b[i]))
        if lo_ + hi_ <= allow[i]: T[i] = hi_
        elif 2 * lo_ >= allow[i]: T[i] = allow[i] / 2
        else: T[i] = allow[i] - lo_
    c1 = smooth_gain(np.where(a <= T, 1.0, T / np.maximum(a, 1e-12))); c2 = smooth_gain(np.where(b <= T, 1.0, T / np.maximum(b, 1e-12)))
    s2 = c1 * kick + c2 * pad
    gf2 = smooth_gain(np.minimum(1, ceiling / np.maximum(np.abs(s2), 1e-9)))
    out_coupled = gf2 * s2
    db = lambda g: -20 * np.log10(np.mean(g))
    for name, gp, gk, gfull, out in (("today (independent)", g2, g1, gf, out_today), ("coupled", c2, c1, gf2, out_coupled)):
        quiet = (t % 0.5) > 0.2                                   # between kicks: the pad alone, under the ceiling
        print(f"  {name:20s}: pad band's mean reduction {db(gp * gfull):5.2f} dB ({db((gp * gfull)[quiet]):4.2f} between kicks),"
              f" kick band's {db(gk * gfull):5.2f} dB, output peak {20 * np.log10(np.max(np.abs(out))):+5.2f} dB")


if __name__ == "__main__":
    part1(); part2(); part3()
