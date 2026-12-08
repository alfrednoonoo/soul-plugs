# Soul Chorus design model (docs/phase6-design/chorus.md). Run: python chorus-model.py
# Part 1, S1: smooth random through Catmull-Rom. Its worst overshoot with points in [-1, 1]; the point
#         range that keeps it within [-1, 1]; and, against today's smoothstep, the curve's rms, the
#         pitch's rms (the slope), |pitch| at the points over its rms, and the share of |pitch|'s
#         variance that repeats every cycle (the test's figures).
# Part 2, S2: Age's drive 1 + 3 Age against 1 + 3 Age^2: THD of the wet at -12 and -6 dBFS (a unit
#         tone through tanh(drive x) / drive, as round 2's model, without the voices' comb).
# Part 3, S3: Flange's first notch: the share of time per octave, Delay 7 ms (the default) and the Slow
#         flange preset's, Depth 100 %, sweeping linearly in delay (today) or in log delay between the
#         same limits; and the log sweep's mean delay against today's.
# Part 4, S5: the voices' mean LFO (what a mono sum hears as a common wobble), Spread 60 % against
#         100 %, for 1 to 6 voices; and the same with Ensemble's 6.7x sine.
import math
import numpy as np

# ----------------------------------------------------------------------------------------- part 1
N = 64
f = (np.arange(N) + 0.5) / N

def smoothstep_curve(p):
    a, b = p[:-1, None], p[1:, None]
    return (a + (b - a) * f * f * (3 - 2 * f)).ravel()

def catmull_curve(p):
    p0, p1, p2, p3 = p[:-3, None], p[1:-2, None], p[2:-1, None], p[3:, None]
    return (0.5 * ((2 * p1) + (-p0 + p2) * f + (2 * p0 - 5 * p1 + 4 * p2 - p3) * f * f
                   + (-p0 + 3 * p1 - 3 * p2 + p3) * f ** 3)).ravel()

def stats(curve):
    slope = np.diff(curve) * N
    mag = np.abs(slope); rms = math.sqrt(np.mean(slope ** 2))
    cyc = mag[: (len(mag) // N) * N].reshape(-1, N)
    profile = cyc.mean(axis=0) / rms
    periodic = np.var(profile * rms) / np.var(mag)
    return math.sqrt(np.mean(curve ** 2)), rms, profile[0], 100 * periodic, np.max(np.abs(curve))

def part1():
    print("Part 1. Smooth random")
    # worst overshoot: search the corners of [-1, 1]^4 and a fine grid of f
    ff = np.linspace(0, 1, 1001)
    worst = 0.0
    for p0 in (-1, 1):
        for p1 in (-1, 1):
            for p2 in (-1, 1):
                for p3 in (-1, 1):
                    c = 0.5 * (2 * p1 + (-p0 + p2) * ff + (2 * p0 - 5 * p1 + 4 * p2 - p3) * ff ** 2
                               + (-p0 + 3 * p1 - 3 * p2 + p3) * ff ** 3)
                    worst = max(worst, np.max(np.abs(c)))
    print(f"  Catmull-Rom's worst value with points in [-1, 1]: {worst:.4f}; points in +-{1 / worst:.3f} keep it within +-1")
    rng = np.random.default_rng(1)
    pts = rng.uniform(-1, 1, 20000)
    print("                               curve rms  pitch rms  |pitch| at points / rms  repeating share  peak")
    for name, curve in (("today: smoothstep, +-1", smoothstep_curve(pts)),
                        ("Catmull-Rom, +-1", catmull_curve(pts)),
                        (f"Catmull-Rom, +-{1 / worst:.2f}", catmull_curve(pts / worst))):
        r, pr, at, rep, pk = stats(curve)
        print(f"  {name:28s} {r:9.3f} {pr:10.3f} {at:16.2f} {rep:20.1f} % {pk:8.3f}")

# ----------------------------------------------------------------------------------------- part 2
def tanh_pade(x):
    x2 = x * x
    y = x * (135135 + x2 * (17325 + x2 * (378 + x2))) / (135135 + x2 * (62370 + x2 * (3150 + x2 * 28)))
    return np.clip(y, -1, 1)

def thd(amplitude, drive):
    n = 4096
    x = amplitude * np.sin(2 * math.pi * 8 * np.arange(n) / n)
    spec = np.abs(np.fft.rfft(tanh_pade(drive * x) / drive))
    return 100 * math.sqrt(sum(spec[8 * k] ** 2 for k in range(2, 40))) / spec[8]

def part2():
    print("\nPart 2. Age's drive: THD of the wet, % at -12 / -6 dBFS")
    for age in (0.10, 0.25, 0.50, 0.80, 1.00):
        a, b = 1 + 3 * age, 1 + 3 * age * age
        print(f"  Age {100 * age:3.0f} %: today drive {a:4.2f}: {thd(10 ** (-12 / 20), a):5.2f} / {thd(10 ** (-6 / 20), a):5.2f}"
              f"    new drive {b:4.2f}: {thd(10 ** (-12 / 20), b):5.2f} / {thd(10 ** (-6 / 20), b):5.2f}")

# ----------------------------------------------------------------------------------------- part 3
def flange_centre(delay_ms):
    return 0.3 * (10 / 0.3) ** (math.log(delay_ms / 1) / math.log(30 / 1))

def part3():
    print("\nPart 3. Flange, Depth 100 %: share of time the first notch spends per octave")
    t = np.linspace(0, 1, 200000, endpoint=False)
    s = np.sin(2 * math.pi * t)
    for delay in (7.0, 3.0, 15.0):
        c = flange_centre(delay)
        lo, hi = 0.05 * c, 1.95 * c
        lin = c + 0.95 * c * s
        logd = np.exp(0.5 * (math.log(lo) + math.log(hi)) + 0.5 * math.log(hi / lo) * s)
        print(f"  Delay {delay:4.1f} ms (centre {c:.2f} ms, notch {1 / (2 * hi * 1e-3):.0f} Hz to {1 / (2 * lo * 1e-3) / 1000:.1f} kHz)")
        for name, d in (("linear in delay (today)", lin), ("linear in log delay", logd)):
            notch = 1 / (2 * d * 1e-3)
            edges = 2.0 ** np.arange(np.floor(np.log2(notch.min())), np.ceil(np.log2(notch.max())) + 1)
            hist, _ = np.histogram(notch, edges)
            shares = [100 * h / len(t) for h in hist]
            print(f"    {name:24s} mean delay {np.mean(d):5.2f} ms; per octave " + " ".join(f"{v:4.1f}" for v in shares)
                  + f"   (max {max(shares):.0f} %)")

# ----------------------------------------------------------------------------------------- part 4
def part4():
    print("\nPart 4. The voices' mean LFO as a share of one voice's (sine; Ensemble's 6.7x sine in brackets)")
    for voices in range(1, 7):
        row = []
        for spread in (0.6, 1.0):
            ph = np.array([spread * v / voices for v in range(voices)])
            main = abs(np.mean(np.exp(2j * math.pi * ph)))
            ens = abs(np.mean(np.exp(2j * math.pi * (6.7 * ph + 0.37 * np.arange(voices)))))
            row.append(f"{100 * main:4.0f} % ({100 * ens:3.0f} %)")
        print(f"  {voices} voices: Spread 60 % {row[0]}   Spread 100 % {row[1]}")

if __name__ == "__main__":
    part1(); part2(); part3(); part4()
