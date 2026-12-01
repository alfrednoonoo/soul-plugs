"""Phase 6, P6-EQ-4: what Soul EQ's linear-phase FIR really does at low frequencies.

A model of eq::LinearPhase::design for one Stereo band: the band's magnitude sampled at the FIR's
L/2 + 1 bins, inverse FFT, centred, a Blackman window over the full length L, then the windowed
FIR's amplitude at a frequency. The band is the analog bell the matched design follows (peak G at
w0, unity at DC, Q widened by sqrt(G) as eq::design does), which below 1 kHz is the matched one to
well under 0.01 dB. Printed: the realised gain and the shortfall (realised - ideal) the graph now
adds in Linear mode, for the test's cases in tests/EqP6Tests.cpp.

Run: python docs/research/phase6/eq-model.py
"""
import numpy as np

RATE = 48000.0


def bell(f, f0, gain_db, q):
    g = 10.0 ** (abs(gain_db) / 20.0)
    qq = q * np.sqrt(g)
    s = 1j * f / f0
    h = (s * s + s * g / qq + 1.0) / (s * s + s / qq + 1.0)
    return np.abs(h) if gain_db >= 0 else 1.0 / np.abs(h)


def realised(length, f, f0, gain_db, q):
    half = length // 2
    bins = np.arange(half + 1) * RATE / length
    spectrum = bell(bins, f0, gain_db, q)
    h = np.fft.irfft(spectrum, length)          # zero phase, centred at 0
    n = np.arange(length)
    blackman = 0.42 - 0.5 * np.cos(2 * np.pi * n / length) + 0.08 * np.cos(4 * np.pi * n / length)
    impulse = h[(n + half) % length] * blackman
    w = 2 * np.pi * f / RATE
    m = np.arange(1, half)
    amplitude = impulse[half] + np.sum((impulse[half + m] + impulse[half - m]) * np.cos(w * m))
    return 20 * np.log10(abs(amplitude))


for length, f0, gain, q, f in ((2048, 60.0, 6.0, 2.0, 60.0), (8192, 60.0, 6.0, 2.0, 60.0), (2048, 1000.0, 6.0, 1.0, 1000.0), (2048, 1000.0, 0.0, 1.0, 1000.0)):
    ideal = 20 * np.log10(bell(f, f0, gain, q)) if gain else 0.0
    got = realised(length, f, f0, gain, q) if gain else realised(length, f, 1000.0, 1e-9, 1.0)
    print(f"L {length}, bell {f0:.0f} Hz {gain:+.0f} dB Q {q}: at {f:.0f} Hz ideal {ideal:+.3f} dB, realised {got:+.3f} dB, shortfall {got - ideal:+.3f} dB")
