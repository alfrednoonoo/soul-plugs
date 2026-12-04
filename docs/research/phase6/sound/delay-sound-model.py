"""Soul Delay sound model (Phase 6 round 2, docs/research/phase6/sound/delay.md).

1. Motion's Random: the walk follows a new random target 4 x Rate times a second through one
   one-pole (DelayDsp.cpp, the walk). The pitch is the read's slope, so each new target turns the
   pitch at once: a corner in the pitch, 4 x Rate times a second. Compared with two one-poles in
   series (the pitch then turns smoothly) at the same rms pitch.
2. Motion on with Feedback: the modulated read is a Hermite read, once per repeat, so the loss
   adds up over the repeats. Its size at 48 and 96 kHz.
3. Tape's curve: u / sqrt(1 + u^2) at drive 1 + 2 x Amount, per pass; THD per pass by level.
4. Taps on the grid: four taps at 1/8, 1/4, 3/8, 1/2 with feedback; how often repeats land on
   the same sample (EchoBoy's Prime Numbers is about this).

Run: py -3 docs/research/phase6/sound/delay-sound-model.py
"""
import math

import numpy as np

fs = 48000.0


def db(x):
    return 20 * np.log10(np.maximum(np.abs(x), 1e-30))


# ---------------------------------------------------------------- 1. the random walk
def walk_pitch(rate=0.8, random=1.0, depth_cents=10.0, seconds=200.0, two_pole=False, seed=7):
    n = int(seconds * fs)
    amp = (2 ** (depth_cents / 1200) - 1) / (2 * math.pi * rate) * fs   # samples
    k = rate * 6.0 / fs
    countdown_len = max(1, int(fs / (rate * 4.0)))
    rng = np.random.default_rng(seed)
    targets = rng.uniform(-1, 1, n // countdown_len + 2)
    tgt = np.repeat(targets, countdown_len)[:n]
    # the one-pole (and a second in series), solved by recursion in blocks for speed
    w = np.empty(n)
    w2 = np.empty(n)
    a = 0.0
    b = 0.0
    k2 = k * 2.0 if two_pole else k   # two poles at twice the corner keep a similar bandwidth
    for i in range(n):
        a += (tgt[i] - a) * (k2 if two_pole else k)
        if two_pole:
            b += (a - b) * k2
            w2[i] = b
        w[i] = a
    walk = w2 if two_pole else w
    pos = amp * random * walk
    vel = np.diff(pos)              # samples per sample
    cents = 1200 * np.log2(1 + vel)
    return cents


print("1. Motion's Random at 100 %, Rate 0.8 Hz, Depth 10 cents: the pitch it makes")
for name, two in (("one one-pole (ours)", False), ("two in series", True)):
    c = walk_pitch(two_pole=two)
    if two:
        c *= rms_ours / math.sqrt(np.mean(c ** 2))   # same rms pitch as ours
    else:
        rms_ours = math.sqrt(np.mean(c ** 2))
    jerk = np.abs(np.diff(c)) * fs          # cents per second, how fast the pitch turns
    spec = np.abs(np.fft.rfft(c * np.hanning(len(c)))) ** 2
    freqs = np.fft.rfftfreq(len(c), 1 / fs)
    above = spec[freqs > 10].sum() / spec.sum()
    print(f"   {name:22s} rms {math.sqrt(np.mean(c ** 2)):.1f} cents, peak {np.max(np.abs(c)):.1f}; "
          f"largest turn {np.max(jerk):7.0f} cents/s; pitch energy above 10 Hz {100 * above:.2f} %")
c = walk_pitch(random=0.3)
print(f"   Random 30 % (the default), ours: rms {math.sqrt(np.mean(c ** 2)):.1f} cents, peak {np.max(np.abs(c)):.1f}")
sine_peak = 10.0
print(f"   (the sine at Random 0 peaks at {sine_peak:.0f} cents and turns at most {2 * math.pi * 0.8 * sine_peak:.0f} cents/s)")


# ---------------------------------------------------------------- 2. Hermite in the loop
def hermite_mag(w, fr):
    z = np.exp(1j * w)
    c = [-0.5 * fr + fr * fr - 0.5 * fr ** 3, 1 - 2.5 * fr * fr + 1.5 * fr ** 3,
         0.5 * fr + 2 * fr * fr - 1.5 * fr ** 3, -0.5 * fr * fr + 0.5 * fr ** 3]
    return abs(sum(c[k] * z ** (1 - k) for k in range(4)))


print("2. Motion on (any Depth), Feedback on: the Hermite read's loss, summed over the repeats")
for rate in (48000.0, 96000.0):
    row = []
    for hz in (5000, 10000, 15000):
        w = 2 * math.pi * hz / rate
        per = db(np.mean([hermite_mag(w, fr) for fr in np.linspace(0, 1, 101)]))
        row.append(f"{hz // 1000} kHz {per:+.2f} dB a repeat, {6 * per:+.1f} by the 6th")
    print(f"   {rate / 1000:.0f} kHz: " + "; ".join(row))
print("   (with Depth 0 the read is whole samples: no loss at any repeat)")

# ---------------------------------------------------------------- 3. Tape's curve
def soft(u):
    return u / np.sqrt(1 + u * u)


def thd(amplitude, drive):
    n = 4096
    t = np.arange(n) / n
    y = soft(drive * amplitude * np.sin(2 * math.pi * 8 * t)) / drive
    s = np.abs(np.fft.rfft(y))
    return math.sqrt(sum(s[8 * k] ** 2 for k in range(2, 40))) / s[8]


print("3. Tape's curve, one pass, THD at -18 / -12 / -6 dBFS")
for amount in (0.25, 0.5, 1.0):
    d = 1 + 2 * amount
    print(f"   Amount {100 * amount:3.0f} % (drive {d:.1f}): " + " / ".join(f"{100 * thd(10 ** (l / 20), d):.2f} %" for l in (-18, -12, -6)))

# ---------------------------------------------------------------- 4. taps on the grid
print("4. Four taps at 1/8, 1/4, 3/8, 1/2 (120 BPM), Feedback 50 % each: repeats on the same sample in the first 4 s")
times = [0.25, 0.5, 0.75, 1.0]
arrivals = {}
for t in times:
    for r in range(1, 40):
        at = round(t * r * fs)
        if at < 4 * fs:
            arrivals[at] = arrivals.get(at, 0) + 1
stacked = {k: v for k, v in arrivals.items() if v > 1}
print(f"   {len(arrivals)} arrival times, {len(stacked)} of them shared by 2 or more repeats "
      f"(most {max(stacked.values())} at once): the grid stacks echoes in phase, so the sum at those times builds up")
