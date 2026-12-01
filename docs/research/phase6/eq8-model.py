"""Phase 6, P6-EQ-8: does Soul EQ's transposed direct form II click when a dynamic band moves fast?

The CI measurement (`eq p6 dynamic modulation`, tests/EqP6Tests.cpp) put the output's energy above
1 kHz next to the input's own, but its input switches level abruptly, so its floor is about -36 dB and
it can't see the -80 dB the item asks about. This model isolates the filter form instead.

Two filters with the same transfer function at every instant, a 100 Hz bell, Q 1 (bilinear, as the
matched design is below 1 kHz to well under 0.01 dB):
  - ours: transposed direct form II, coefficients worked out every 16 samples and ramped linearly
    per sample between them (EqDsp::filterChunk's moving path);
  - the reference: a TPT state-variable bell (Simper), its gain ramped per sample over the same
    16-sample points, a form known to stay clean under modulation.
Both follow the same gain trajectory: the detector's change, 0 dB while quiet and -24 dB while loud
(attack 0.01 ms, so a jump at the 8-sample clock; release 60 ms), with the input a 100 Hz sine
switching between -6 and -24 dBFS every 0.1 s through 2 ms raised-cosine edges (so the input itself
has almost nothing above 1 kHz).

Printed, per case: the output's energy above 1 kHz against its whole, for each form, and the
difference between the forms (ours - reference) against the whole output.

Run: python docs/research/phase6/eq8-model.py
"""
import numpy as np

RATE = 48000.0
STEP = 16
F0, Q = 100.0, 1.0


def rbj_bell(gain_db):
    a = 10.0 ** (gain_db / 40.0)
    w = 2 * np.pi * F0 / RATE
    alpha = np.sin(w) / (2 * Q)
    b0, b1, b2 = 1 + alpha * a, -2 * np.cos(w), 1 - alpha * a
    a0, a1, a2 = 1 + alpha / a, -2 * np.cos(w), 1 - alpha / a
    return np.array([b0, b1, b2, a1, a2]) / a0


def input_signal(n, edge_ms):
    t = np.arange(n)
    period = int(0.1 * RATE)
    edge = max(1, int(edge_ms * 1e-3 * RATE))
    level = np.empty(n)
    for i in range(n):
        phase = i % (2 * period)
        loud = phase >= period
        pos = phase - (period if loud else 0)
        lo, hi = 10 ** (-24 / 20), 10 ** (-6 / 20)
        a, b = (lo, hi) if loud else (hi, lo)
        x = min(1.0, pos / edge)
        mix = 0.5 - 0.5 * np.cos(np.pi * x)
        level[i] = a + (b - a) * mix if i >= period or loud else lo
    return level * np.sin(2 * np.pi * 100.0 * t / RATE), level


def gain_trajectory(level, attack_ms, release_ms):
    # The change in dB at each 8-sample clock: -24 dB while the level is above -12 dBFS, an
    # attack/release one-pole towards it.
    n = len(level)
    target = np.where(level > 10 ** (-12 / 20), -24.0, 0.0)
    ca = np.exp(-8.0 / (attack_ms * 1e-3 * RATE))
    cr = np.exp(-8.0 / (release_ms * 1e-3 * RATE))
    g = np.zeros(n)
    state = 0.0
    for i in range(0, n, 8):
        c = ca if target[i] < state else cr
        state = target[i] + c * (state - target[i])
        g[i:i + 8] = state
    return g


def tdf2(x, gain):
    y = np.empty_like(x)
    z1 = z2 = 0.0
    n = len(x)
    for start in range(0, n, STEP):
        c0 = rbj_bell(gain[start])
        c1 = rbj_bell(gain[min(start + STEP, n - 1)])
        d = (c1 - c0) / STEP
        c = c0.copy()
        for i in range(start, min(start + STEP, n)):
            b0, b1, b2, a1, a2 = c
            out = b0 * x[i] + z1
            z1 = b1 * x[i] - a1 * out + z2
            z2 = b2 * x[i] - a2 * out
            y[i] = out
            c += d
    return y


def svf(x, gain):
    # Simper's TPT bell: same bilinear response as the RBJ bell above at every instant.
    y = np.empty_like(x)
    ic1 = ic2 = 0.0
    n = len(x)
    g_w = np.tan(np.pi * F0 / RATE)
    for start in range(0, n, STEP):
        d0, d1 = gain[start], gain[min(start + STEP, n - 1)]
        for k, i in enumerate(range(start, min(start + STEP, n))):
            db = d0 + (d1 - d0) * k / STEP
            a = 10.0 ** (db / 40.0)
            kk = 1.0 / (Q * a)
            a1 = 1.0 / (1.0 + g_w * (g_w + kk))
            a2 = g_w * a1
            a3 = g_w * a2
            v3 = x[i] - ic2
            v1 = a1 * ic1 + a2 * v3
            v2 = ic2 + a2 * ic1 + a3 * v3
            ic1 = 2 * v1 - ic1
            ic2 = 2 * v2 - ic2
            y[i] = x[i] + kk * (a * a - 1.0) * v1
    return y


def high_share(sig, total):
    size = 1 << 15
    seg = sig[-size:] * np.hanning(size)
    spec = np.abs(np.fft.rfft(seg)) ** 2
    freqs = np.fft.rfftfreq(size, 1 / RATE)
    return 10 * np.log10(spec[freqs > 1000].sum() / total + 1e-30)


def total_power(sig):
    size = 1 << 15
    seg = sig[-size:] * np.hanning(size)
    return (np.abs(np.fft.rfft(seg)) ** 2)[1:].sum()


if __name__ == "__main__":
    n = int(1.5 * RATE)
    for attack in (0.01, 0.1, 1.0, 10.0):
        x, level = input_signal(n, 2.0)
        gain = gain_trajectory(level, attack, 60.0)
        ours, ref = tdf2(x, gain), svf(x, gain)
        tot = total_power(ours)
        print(f"attack {attack:5.2f} ms: input above 1 kHz {high_share(x, total_power(x)):6.1f} dB; "
              f"TDF-II {high_share(ours, tot):6.1f} dB; SVF {high_share(ref, total_power(ref)):6.1f} dB; "
              f"difference above 1 kHz {high_share(ours - ref, tot):6.1f} dB, whole difference "
              f"{10 * np.log10(total_power(ours - ref) / tot + 1e-30):6.1f} dB")
