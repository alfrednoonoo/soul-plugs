# Soul EQ design model (docs/phase6-design/eq.md). Run: python eq-model.py
# Round 2's model (docs/research/phase6/sound/eq-sound-model.py) gives S1 to S4 and S7's figures; this adds:
# Part 1, S5: the proportional bell. Q_eff = Q x sqrt(max(|G|, 0.75 dB) / 12 dB), so a bell at 12 dB is
#   today's and one at 3 dB is twice as wide. The bandwidth (octaves) between the points at half the peak's
#   dB, Constant against Proportional, Q 1 and 2, at 1.5 to 18 dB; and the area under the dB curve.
#   The bell is the analog prototype EQ's matched design follows (peak G, Q widened by sqrt(G)).
# Part 2, EQ-6: linear phase at 2048 to 65536 points (48 kHz) with today's Blackman, Hann and Kaiser
#   (beta 6). The design as LinearPhase.cpp: the magnitude sampled at L/2 + 1 bins, inverse FFT, centred,
#   windowed over L. For three low cases (an 80 Hz 12 dB/oct high pass, a 60 Hz Q 2 +6 dB bell, a 40 Hz
#   Q 4 -9 dB cut) and two high ones (a 10 kHz Q 8 -12 dB cut, a 15 kHz 48 dB/oct low pass): the largest error against the analog magnitude from 20 Hz to 20 kHz, and
#   the largest error above 1 kHz (where a lighter window's sidelobes show). And the pre-ring of the 60 Hz
#   bell (how long before the peak its 1 ms RMS is over -60 dB of the peak).
import math
import numpy as np

RATE = 48000.0


def bell(f, f0, gain_db, q):
    g = 10.0 ** (abs(gain_db) / 20.0)
    qq = q * np.sqrt(g)
    s = 1j * f / f0
    h = (s * s + s * g / qq + 1.0) / (s * s + s / qq + 1.0)
    return np.abs(h) if gain_db >= 0 else 1.0 / np.abs(h)


def proportional_q(q, gain_db):
    return q * math.sqrt(max(abs(gain_db), 0.75) / 12.0)


def bandwidth_oct(f0, gain_db, q):
    f = f0 * 2.0 ** np.linspace(-6, 6, 24001)
    db = 20 * np.log10(bell(f, f0, gain_db, q))
    half = gain_db / 2
    inside = np.nonzero(np.abs(db) >= abs(half))[0]
    area = np.trapezoid(np.abs(db), np.log2(f))
    return math.log2(f[inside[-1]] / f[inside[0]]), area


def part1():
    print("Part 1. S5: bandwidth at half the peak (octaves), and the area under |dB| (dB x octaves)")
    print("   Q   gain   Constant          Proportional (Q_eff)")
    for q in (1.0, 2.0):
        for g in (1.5, 3.0, 6.0, 12.0, 18.0):
            bc, ac = bandwidth_oct(1000.0, g, q)
            qe = proportional_q(q, g)
            bp, ap = bandwidth_oct(1000.0, g, qe)
            print(f"   {q:3.0f} {g:+5.1f}  {bc:5.2f} oct {ac:6.2f}    {bp:5.2f} oct {ap:6.2f}  (Q {qe:.2f})")


def hp2(f, fc):
    return 1.0 / np.sqrt(1.0 + (fc / np.maximum(f, 1e-9)) ** 4)


WINDOWS = {
    "Blackman": lambda L: 0.42 - 0.5 * np.cos(2 * np.pi * np.arange(L) / L) + 0.08 * np.cos(4 * np.pi * np.arange(L) / L),
    "Hann": lambda L: 0.5 - 0.5 * np.cos(2 * np.pi * np.arange(L) / L),
    "Kaiser 6": lambda L: np.kaiser(L + 1, 6.0)[:L],
}


def design(mag_fn, L, window):
    bins = np.arange(L // 2 + 1) * RATE / L
    h = np.fft.irfft(mag_fn(bins), L)
    h = np.roll(h, L // 2) * WINDOWS[window](L)
    return h


def realised_db(h, freqs):
    n = 1 << int(math.ceil(math.log2(len(h) * 4)))
    H = np.abs(np.fft.rfft(h, n))
    grid = np.arange(n // 2 + 1) * RATE / n
    return 20 * np.log10(np.maximum(np.interp(freqs, grid, H), 1e-12))


def part2():
    print("\nPart 2. EQ-6: linear phase, worst error against analog (dB): 20 Hz-20 kHz / above 1 kHz")
    cases = (("80 Hz HP 12 dB/oct", lambda f: hp2(f, 80.0)),
             ("60 Hz Q 2 +6 dB", lambda f: bell(f, 60.0, 6.0, 2.0)),
             ("40 Hz Q 4 -9 dB", lambda f: bell(f, 40.0, -9.0, 4.0)),
             ("10 kHz Q 8 -12 dB", lambda f: bell(f, 10000.0, -12.0, 8.0)),
             ("15 kHz LP 48 dB/oct", lambda f: 1.0 / np.sqrt(1.0 + (f / 15000.0) ** 16)))
    freqs = 20.0 * 1000.0 ** np.linspace(0, 1, 4000)
    hi = freqs > 1000.0
    lengths = (2048, 4096, 8192, 16384, 32768, 65536)
    for name, fn in cases:
        ideal = 20 * np.log10(np.maximum(fn(freqs), 1e-12))
        # the high pass's deep stop band: compare only where the ideal is above -40 dB
        ok = ideal > -40.0
        print(f"   {name}")
        for window in WINDOWS:
            cells = []
            for L in lengths:
                err = realised_db(design(fn, L, window), freqs) - ideal
                cells.append(f"{np.max(np.abs(err[ok])):5.2f}/{np.max(np.abs(err[ok & hi])):.3f}")
            print(f"      {window:9s} " + "  ".join(f"{L:>5d}: {c}" for L, c in zip(lengths, cells)))
    print("\n   Pre-ring: ms before the peak where the 1 ms RMS passes -60 dB of the peak")
    for bname, bfn in (("60 Hz Q 2 +6", lambda f: bell(f, 60.0, 6.0, 2.0)), ("40 Hz Q 4 -9", lambda f: bell(f, 40.0, -9.0, 4.0))):
      for window in WINDOWS:
        cells = []
        for L in lengths:
            h = design(bfn, L, window)
            c = L // 2
            box = int(RATE / 1000)
            env = np.sqrt(np.convolve(h * h, np.ones(box) / box, mode="same"))
            above = np.nonzero(env[:c] > env.max() * 1e-3)[0]
            cells.append((c - above[0]) / RATE * 1000 if len(above) else 0.0)
        print(f"      {bname} {window:9s} " + "  ".join(f"{L:>5d}: {v:5.1f}" for L, v in zip(lengths, cells)))
    print("\n   Latency (L/2 + L/16, as today's partitions), at 48 kHz:")
    print("      " + "  ".join(f"{L}: {L // 2 + L // 16} ({(L // 2 + L // 16) / 48:.0f} ms)" for L in lengths))


if __name__ == "__main__":
    part1(); part2()
