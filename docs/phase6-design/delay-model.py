# Soul Delay design model (docs/phase6-design/delay.md). Run: python delay-model.py
# Part 1, S1: Motion's random part. Today: a step target redrawn 4 x Rate times a second through one
#         one-pole (coefficient 6 x Rate / fs), DelayDsp.cpp:989-996. Revision 2: the same targets
#         through two one-poles at twice the corner. The pitch is the read's slope; the offset is
#         amplitude x (1 + motion), amplitude chosen so the sine's peak pitch is Depth. For each:
#         rms and peak pitch against Depth, the largest change in one sample, the share above 10 Hz;
#         and the gain on the new walk that holds its peak within 10 % of Depth over 10 minutes.
# Part 2, DELAY-8: Flutter. White noise through two second-order band-passes at 8 Hz (Q 0.7), scaled so
#         Flutter 100 % is 3 cents rms; its pitch spectrum's peak and band, its peak pitch, and the
#         delay excursion it needs (so the read's fixed lead can be set).
# Part 3, S2: off the grid. Four taps at 1/8, 1/4, 3/8, 1/2 at 120 BPM and one at 30 ms, at 48 kHz:
#         each loop's length moved to the nearest prime sample count (within 1 ms); how many repeats
#         of different taps land on the same sample in the first 4 s, today and nudged; and how far
#         each tap has drifted from the grid by 4 s.
import math
import numpy as np

FS = 48000.0

def cents_of_slope(s):
    # the read moves back s samples per sample -> playback speed 1 - s
    return -1200 * np.log2(np.maximum(1 - s, 1e-9))

def walk(rate_hz, seconds, poles, gain=1.0, seed=7):
    n = int(seconds * FS)
    rng = np.random.default_rng(seed)
    count = max(1, int(FS / (rate_hz * 4)))
    targets = np.repeat(rng.uniform(-1, 1, n // count + 2), count)[:n]
    c = rate_hz * (6.0 if poles == 1 else 12.0) / FS
    y = targets.copy(); a = 0.0; b = 0.0
    for i in range(n):           # per-sample one-poles (vectorising them isn't worth it here)
        a += (targets[i] - a) * c
        if poles == 2:
            b += (a - b) * c
            y[i] = b
        else:
            y[i] = a
    return gain * y

def part1():
    print("Part 1. Motion's random part: Rate 0.8 Hz, Depth 10 cents, Random 100 %")
    rate, depth = 0.8, 10.0
    amplitude = (2 ** (depth / 1200) - 1) / (2 * math.pi * rate) * FS
    t = np.arange(int(60 * FS)) / FS
    sine = np.sin(2 * math.pi * rate * t)
    def report(name, motion):
        off = amplitude * (1 + motion)
        p = cents_of_slope(np.diff(off))
        spec = np.abs(np.fft.rfft(p - p.mean())) ** 2
        freqs = np.fft.rfftfreq(len(p), 1 / FS)
        high = spec[freqs > 10].sum() / spec.sum()
        print(f"  {name:34s} rms {np.sqrt(np.mean(p ** 2)):5.2f}  peak {np.max(np.abs(p)):5.2f}  largest step {np.max(np.abs(np.diff(p))):6.3f}  above 10 Hz {100 * high:4.1f} %")
    report("sine (the reference)", sine)
    w1 = walk(rate, 60, 1)
    report("today: one one-pole", w1)
    w2 = walk(rate, 60, 2)
    report("two one-poles, gain 1", w2)
    # the gain that holds the peak within 1.1 x Depth over 10 minutes (several seeds)
    peaks = []
    for seed in range(10):
        w = walk(rate, 60, 2, seed=seed)
        peaks.append(np.max(np.abs(cents_of_slope(np.diff(amplitude * (1 + w))))))
    g = 1.1 * depth / max(peaks)
    report(f"two one-poles, gain {g:.2f}", walk(rate, 60, 2, gain=g))
    print(f"  (gain {g:.2f}: the largest peak over 10 one-minute runs at 1.1 x Depth)")
    # the walk's range: offset must stay >= 0 -> |motion| <= 1
    print(f"  walk range with gain {g:.2f}: {np.max(np.abs(walk(rate, 60, 2, gain=g))):.2f} (must stay within 1)")
    for r in (0.1, 3.0, 10.0):
        w = walk(r, 30, 2, gain=g)
        amp = (2 ** (depth / 1200) - 1) / (2 * math.pi * r) * FS
        p = cents_of_slope(np.diff(amp * (1 + w)))
        print(f"  Rate {r:4.1f} Hz: peak {np.max(np.abs(p)):5.2f} cents, rms {np.sqrt(np.mean(p ** 2)):5.2f}")

def part2():
    print("\nPart 2. Flutter: noise through two band-passes at 8 Hz, Q 0.7, 3 cents rms at 100 %")
    fs2 = 2000.0                       # the pitch is slow: modelled at 2 kHz (the DSP runs it per sample)
    n = int(600 * fs2)
    rng = np.random.default_rng(3)
    x = rng.standard_normal(n)
    f0, q = 8.0, 0.7
    w0 = 2 * math.pi * f0 / fs2; alpha = math.sin(w0) / (2 * q)
    b0, b2 = alpha, -alpha; a0, a1, a2 = 1 + alpha, -2 * math.cos(w0), 1 - alpha
    pitch = np.empty(n); x1 = x2 = y1 = y2 = 0.0
    for i in range(n):
        y = (b0 * x[i] + b2 * x2 - a1 * y1 - a2 * y2) / a0
        x2, x1, y2, y1 = x1, x[i], y1, y
        pitch[i] = y
    x = pitch.copy(); x1 = x2 = y1 = y2 = 0.0       # the same band-pass again: 12 dB/oct each side
    for i in range(n):
        y = (b0 * x[i] + b2 * x2 - a1 * y1 - a2 * y2) / a0
        x2, x1, y2, y1 = x1, x[i], y1, y
        pitch[i] = y
    pitch *= 3.0 / np.sqrt(np.mean(pitch ** 2))     # cents
    spec = np.abs(np.fft.rfft(pitch)) ** 2
    freqs = np.fft.rfftfreq(n, 1 / fs2)
    k = int(0.5 / (freqs[1] - freqs[0]))
    sm = np.convolve(spec, np.ones(k) / k, mode="same")
    band = lambda lo, hi: spec[(freqs >= lo) & (freqs < hi)].sum() / spec.sum()
    print(f"  spectrum peak {freqs[np.argmax(sm)]:.1f} Hz; share 5-15 Hz {100 * band(5, 15):.0f} %, under 2 Hz {100 * band(0, 2):.1f} %, over 30 Hz {100 * band(30, 1e9):.1f} %")
    print(f"  peak pitch over 10 minutes {np.max(np.abs(pitch)):.1f} cents; over 12 cents (4 x rms) {100 * np.mean(np.abs(pitch) > 12):.3f} % of the time")
    pitch = 12 * np.tanh(pitch / 12)                # the design's soft limit
    slope = 2 ** (pitch / 1200) - 1
    excursion = np.cumsum(slope) * (FS / fs2)       # in samples at 48 kHz
    excursion -= np.convolve(excursion, np.ones(int(fs2)) / fs2, mode="same")   # the slow drift a leak removes
    excursion -= excursion.mean()
    print(f"  the read's excursion: {np.max(np.abs(excursion)):.2f} samples at 48 kHz (lead needed: about {np.max(np.abs(excursion)) / FS * 1000:.2f} ms)")

def nearest_prime(n, limit):
    def is_prime(k):
        if k < 2: return False
        if k % 2 == 0: return k == 2
        r = int(math.isqrt(k))
        for d in range(3, r + 1, 2):
            if k % d == 0: return False
        return True
    for d in range(0, limit + 1):
        for c in (n + d, n - d):
            if is_prime(c): return c
    return n

def part3():
    print("\nPart 3. Off the grid: 1/8, 1/4, 3/8, 1/2 at 120 BPM and 30 ms, 48 kHz, the first 4 s")
    lengths_ms = [250, 500, 750, 1000, 30]
    base = [int(round(ms * FS / 1000)) for ms in lengths_ms]
    nudged = [nearest_prime(n, int(FS / 1000)) for n in base]
    for ms, b, p in zip(lengths_ms, base, nudged):
        reps = int(4 * FS) // p
        print(f"  {ms:5d} ms: {b} -> {p} samples ({(p - b) / FS * 1000:+.3f} ms); after 4 s ({reps} repeats) {(p - b) * reps / FS * 1000:+.2f} ms off the grid")
    def collisions(lengths):
        hits = {}
        for i, L in enumerate(lengths):
            for k in range(1, int(4 * FS) // L + 1):
                hits.setdefault(k * L, set()).add(i)
        return sum(1 for s in hits.values() if len(s) > 1)
    print(f"  samples where repeats of two or more taps coincide: today {collisions(base)}, nudged {collisions(nudged)}")

if __name__ == "__main__":
    part1(); part2(); part3()
