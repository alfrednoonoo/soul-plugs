# Soul Room sound model (Phase 6 round 2). Three questions:
#  1. How the decay time falls with frequency: each line's damping one-pole
#     (RoomDsp.cpp:493-503) gives T60 = Decay at DC and Decay x (1 - 0.7 Damping) at
#     Nyquist. Where between those does 4, 8 or 16 kHz land, at 44.1 to 192 kHz, and how does
#     that compare with air absorption (ISO 9613-1) in a space of the same RT?
#  2. Linear interpolation inside the loop (Eco, Normal): with Mod above 0 the read's fraction
#     sweeps all values, and each pass is a small low-pass. How much does that shorten the high
#     frequencies' decay, against Mod 0 (whole-sample reads) and High (Lagrange)?
#  3. The shimmer heads: the same two-head shifter as Soul Verb (see verb-sound-model.py).
#
# Run: python docs/research/phase6/sound/room-sound-model.py
import math
import numpy as np

LINE_MS = [40.0, 43.1, 46.7, 49.9, 53.3, 57.6, 61.2, 65.9, 70.3, 74.6, 79.7, 84.1, 89.9, 95.3, 101.6, 108.7]
SPEED = 343.0


def size_scale(size):
    return 0.25 + 0.75 * size


def air_db_per_m(f, T=293.15, rh=50.0):
    T0, T01 = 293.15, 273.16
    psat = 10 ** (-6.8346 * (T01 / T) ** 1.261 + 4.6151)
    h = rh * psat
    fro = 24 + 4.04e4 * h * (0.02 + h) / (0.391 + h)
    frn = (T / T0) ** -0.5 * (9 + 280 * h * math.exp(-4.170 * ((T / T0) ** (-1 / 3) - 1)))
    return 8.686 * f * f * (1.84e-11 * (T / T0) ** 0.5 + (T / T0) ** -2.5 * (
        0.01275 * math.exp(-2239.1 / T) / (fro + f * f / fro) + 0.1068 * math.exp(-3352 / T) / (frn + f * f / frn)))


def loop_t60(f, fs, decay, damping, size, interp_loss_db=0.0):
    """Mean over the 16 lines of the per-frequency T60 the damping one-pole gives."""
    w = 2 * math.pi * f / fs
    highs = decay * (1 - 0.7 * damping)
    rates = []
    for ms in LINE_MS:
        d = round(ms * size_scale(size) * fs / 1000)
        g = 10 ** (-3 * d / (fs * decay))
        gh = 10 ** (-3 * d / (fs * highs))
        r = gh / g
        b = (1 - r) / (1 + r)
        mag = g * (1 - b) / abs(1 - b * complex(math.cos(w), -math.sin(w)))
        db_per_pass = -20 * math.log10(mag) + interp_loss_db
        rates.append(db_per_pass / (d / fs))   # dB per second
    return 60.0 / (sum(rates) / len(rates))


def linear_interp_loss_db(f, fs):
    """Mean loss in dB per pass of a linear-interpolated read whose fraction is uniform on [0, 1)."""
    w = 2 * math.pi * f / fs
    fr = np.linspace(0, 1, 2001)[:-1]
    mag2 = 1 - 2 * fr * (1 - fr) * (1 - math.cos(w))
    return float(-np.mean(10 * np.log10(mag2)))


def lagrange_loss_db(f, fs):
    w = 2 * math.pi * f / fs
    fr = np.linspace(0, 1, 2001)[:-1]
    # 4-point Lagrange taps for x[-1], x0, x1, x2 at delay fr (as RoomDsp.cpp:657-668)
    z = np.exp(-1j * w * np.arange(-1, 3))
    hm1 = -fr * (fr - 1) * (fr - 2) / 6
    h0 = (fr + 1) * (fr - 1) * (fr - 2) / 2
    h1 = -(fr + 1) * fr * (fr - 2) / 2
    h2 = (fr + 1) * fr * (fr - 1) / 6
    H = hm1 * z[0] + h0 * z[1] + h1 * z[2] + h2 * z[3]
    return float(-np.mean(20 * np.log10(np.abs(H))))


def main():
    decay, damping, size = 1.8, 0.45, 0.55   # Room's defaults
    freqs = [1000, 2000, 4000, 8000, 12000, 16000]
    print("1. T60 / Decay by frequency at Room's defaults (Decay 1.8 s, Damping 45 %, Size 55 %),")
    print("   whole-sample reads (Mod 0):\n")
    print("   rate (kHz) " + " ".join(f"{f:>7}" for f in freqs))
    for fs in [44100, 48000, 96000, 192000]:
        print(f"   {fs / 1000:>9.1f} " + " ".join(f"{loop_t60(f, fs, decay, damping, size) / decay:7.2f}" for f in freqs))
    air = [60.0 / (60.0 / decay + air_db_per_m(f) * SPEED) / decay for f in freqs]
    print("   air only  " + " ".join(f"{a:7.2f}" for a in air))
    print("   (air only: Decay's rate at every frequency plus 343 x alpha(f) dB/s)\n")

    print("   Damping 100 % at 48 kHz:  " + " ".join(f"{loop_t60(f, 48000, decay, 1.0, size) / decay:5.2f}" for f in freqs))
    print("   Damping 0 % (flat): all 1.00\n")

    print("2. Extra loss of the read per pass, dB, Mod > 0 (fraction sweeping), 48 kHz:")
    for f in [4000, 8000, 12000, 16000]:
        print(f"   {f:>5} Hz  linear {linear_interp_loss_db(f, 48000):.3f}  Lagrange {lagrange_loss_db(f, 48000):.4f}")
    print("\n   T60 / Decay at 48 kHz, defaults, with that loss added (Normal, Mod > 0) against Mod 0:")
    for f in [4000, 8000, 12000, 16000]:
        a = loop_t60(f, 48000, decay, damping, size)
        b = loop_t60(f, 48000, decay, damping, size, linear_interp_loss_db(f, 48000))
        c = loop_t60(f, 48000, decay, damping, size, lagrange_loss_db(f, 48000))
        print(f"   {f:>5} Hz  Mod 0 {a / decay:.2f}   Normal {b / decay:.2f}   High {c / decay:.2f}")
    print("\n   the same at 96 kHz:")
    for f in [4000, 8000, 16000]:
        a = loop_t60(f, 96000, decay, damping, size)
        b = loop_t60(f, 96000, decay, damping, size, linear_interp_loss_db(f, 96000))
        print(f"   {f:>5} Hz  Mod 0 {a / decay:.2f}   Normal {b / decay:.2f}")


if __name__ == "__main__":
    main()
