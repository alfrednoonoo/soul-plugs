"""Soul Harmony sound model (Phase 6 round 2, docs/research/phase6/sound/harmony.md).

Humanize moves each voice's Lag by up to +-10 ms (at 100 %) along a smooth random curve at
0.7 Hz (HarmonyDsp::humanizeDrift, cosine between random points), through a 30 ms smoother, read
with linear interpolation. A delay that moves changes the pitch by its slope, so the timing drift
also detunes the voice, on top of Humanize's own pitch drift (+-12 cents at 100 %).

1. The detune from the timing drift, and from the pitch drift, at Humanize 30 % and 100 %.
2. The linear read of the moving delay: the fraction runs through 0..1 at slope x rate times a
   second, so the read's high-frequency loss swings at that rate (an AM on the top partials).

Run: py -3 docs/research/phase6/sound/harmony-sound-model.py
"""
import math

import numpy as np

fs = 48000.0
hz = 0.7


def hash_u(i, voice, which):
    x = (int(i) * 2654435761 ^ (voice * 977 + which * 7919 + 12345)) & 0xFFFFFFFF
    # the C++ hashValue is an integer mixer; any good mixer gives the same statistics
    x ^= x >> 16; x = (x * 0x7FEB352D) & 0xFFFFFFFF; x ^= x >> 15; x = (x * 0x846CA68B) & 0xFFFFFFFF; x ^= x >> 16
    return x / 2147483647.5 - 1.0


def drift(t, voice, which):
    pos = t * hz
    step = np.floor(pos).astype(np.int64)
    frac = pos - step
    a = np.array([hash_u(s, voice, which) for s in step])
    b = np.array([hash_u(s + 1, voice, which) for s in step])
    return a + (b - a) * (0.5 - 0.5 * np.cos(np.pi * frac))


seconds = 600.0
hop = 0.002                       # the lag target is set on the hop clock
t = np.arange(0, seconds, hop)
print("1. Detune per voice (cents), 10 minutes, three voices pooled")
for humanize in (0.3, 1.0):
    timing_cents, pitch_cents = [], []
    for v in range(3):
        lag_s = (15.0 * (0.8 + 0.2 * v) + humanize * 10.0 * drift(t, v, 0)) / 1000.0
        # the 30 ms smoother barely changes a 0.7 Hz curve's slope
        slope = np.gradient(lag_s, hop)                  # seconds of delay per second
        timing_cents.append(-1200 * np.log2(1 + slope))  # a growing delay lowers the pitch
        pitch_cents.append(humanize * 12.0 * drift(t, v, 1))
    tc = np.concatenate(timing_cents)
    pc = np.concatenate(pitch_cents)
    both = tc + pc
    print(f"   Humanize {100 * humanize:3.0f} %: from the timing drift rms {np.sqrt(np.mean(tc ** 2)):4.1f}, peak {np.max(np.abs(tc)):4.1f};"
          f" from the pitch drift rms {np.sqrt(np.mean(pc ** 2)):4.1f}, peak {np.max(np.abs(pc)):4.1f};"
          f" together peak {np.max(np.abs(both)):4.1f}, over 10 cents {100 * np.mean(np.abs(both) > 10):4.1f} % of the time")
    if humanize == 0.3:
        frac_rate = np.abs(np.concatenate([np.gradient((15.0 * (0.8 + 0.2 * v) + humanize * 10.0 * drift(t, v, 0)) / 1000.0, hop) for v in range(3)])) * fs
        print(f"   the read's fraction cycles at a median {np.median(frac_rate):.0f} Hz, up to {np.max(frac_rate):.0f} Hz")

print("2. Linear read: high-frequency gain against the fraction (48 kHz)")
for f in (5000, 8000, 10000):
    w = 2 * math.pi * f / fs
    g = np.array([abs(1 - fr + fr * np.exp(-1j * w)) for fr in np.linspace(0, 1, 201)])
    depth = (g.max() - g.min()) / (g.max() + g.min())
    print(f"   {f / 1000:.0f} kHz: {20 * np.log10(g.min()):+.2f} dB at half a sample; as an AM, sidebands {20 * np.log10(depth / 2):+.0f} dB"
          f" at the fraction's rate")
print("   held still (the fraction fixed), the same loss is a steady tilt, no sidebands")
