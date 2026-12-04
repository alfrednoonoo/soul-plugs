# Soul Verb sound model (Phase 6 round 2). Four questions:
#  1. How the Reverb generator's decay time falls with frequency (octave-band T30 of the
#     library's IRs) against what air absorption does to a real space of the same mid RT
#     (ISO 9613-1), and Beranek's treble ratio.
#  2. Whether Damping's sweeping one-pole makes a curved decay at high frequencies (early
#     decay faster or slower than the late one): EDT against T30 per octave.
#  3. The early part: clarity C80 and the early-reflection pattern's comb colour, on the
#     library's rooms and halls.
#  4. Freeze and Shimmer: the amplitude fluctuation a random-phase freeze puts on a steady
#     tone, and the power dip of the shimmer shifter's grain crossfade on a diffuse tail.
#
# The generator is a replica of addReverbExtended (plugins/verb/src/IrBuilder.cpp:539-681):
# the same envelope, density mask, band multipliers, damping and early pattern. Its noise is
# numpy's, not juce::Random, and the band split is done with the Butterworth magnitudes in the
# FFT domain (zero phase), which changes the fine structure but not the band energies that
# T30, EDT and C80 read.
#
# Run: python docs/research/phase6/sound/verb-sound-model.py
import math
import numpy as np

FS = 48000.0
SPEED = 343.0
LN60 = 6.907755278982137


# --- the generator ------------------------------------------------------------------------

def box(early, size):
    if early == 1:  # Room
        return (size, 0.75 * size, 0.45 * size), 3, 0.80
    return (size, 0.6 * size, 0.5 * size), 2, 0.85


def image(n, length, pos):
    return n * length + (pos if n % 2 == 0 else length - pos)


def early_pattern(early, size, source_side=0, ear_side=0):
    if early not in (1, 2):
        return []
    dims, order, absorb = box(early, size)
    src = (0.3 * dims[0], (0.4 if source_side == 0 else 0.6) * dims[1], 0.5 * dims[2])
    ear = (0.7 * dims[0], 0.5 * dims[1] + (-0.09 if ear_side == 0 else 0.09), 0.4 * dims[2])
    direct = math.dist(src, ear)
    out = []
    for nx in range(-order, order + 1):
        for ny in range(-order, order + 1):
            for nz in range(-order, order + 1):
                k = abs(nx) + abs(ny) + abs(nz)
                if k == 0 or k > order:
                    continue
                p = (image(nx, dims[0], src[0]), image(ny, dims[1], src[1]), image(nz, dims[2], src[2]))
                d = math.dist(p, ear)
                out.append(((d - direct) / SPEED, absorb ** k * direct / d))
    return sorted(out)


def butter4_mag(f, fc, high):
    r = (f / fc) ** 8
    return np.sqrt(r / (1 + r)) if high else np.sqrt(1 / (1 + r))


def generate(r, seed=1, channel=0):
    """One direct path (LL) of the Reverb generator for a recipe dict r."""
    length_s, decay = r["length"], r["decay"]
    density, damping = r.get("density", 80) / 100, r.get("damping", 40) / 100
    lowm, highm = r.get("lowDecay", 1.0), r.get("highDecay", 1.0)
    size, build = r.get("size", 20), r.get("buildUp", 100) / 1000
    early = r.get("early", 0)
    n = int(length_s * FS)
    rng = np.random.default_rng(seed)
    t = np.arange(n) / FS
    fill = np.minimum(1.0, t / build) if build > 0 else np.ones(n)
    p0 = 0.02 + 0.98 * density ** 2
    prob = np.ones(n) if early == 3 else p0 + (1 - p0) * fill
    keep = rng.random(n) < prob
    ramps = early in (1, 2)
    amp = np.where(keep, (fill if ramps else 1.0) / np.sqrt(prob), 0.0)
    banded = lowm != 1.0 or highm != 1.0
    f = np.fft.rfftfreq(n, 1 / FS)
    total = np.zeros(n)
    mults = [lowm, 1.0, highm] if banded else [1.0]
    for b, m in enumerate(mults):
        x = (rng.random(n) * 2 - 1) * amp
        if banded:
            X = np.fft.rfft(x)
            if b == 0:
                X *= butter4_mag(f, 250, False)
            elif b == 2:
                X *= butter4_mag(f, 4000, True)
            else:
                X *= butter4_mag(f, 250, True) * butter4_mag(f, 4000, False)
            x = np.fft.irfft(X, n)
        total += x * np.exp(-LN60 * t / (decay * m))
    if ramps:
        for sec, g in early_pattern(early, size, channel, channel):
            i = int(round(sec * FS))
            if i < n:
                total[i] += 3.0 * g
    # Damping: the one-pole whose cutoff falls from 20 kHz, floor 200 Hz.
    if damping > 0:
        cutoff = np.maximum(200.0, 20000.0 * np.exp(-t * damping * 4.0 / decay))
        coef = 1 - np.exp(-2 * math.pi * cutoff / FS)
        out = np.empty(n)
        s = 0.0
        tl, cl = total.tolist(), coef.tolist()
        for i in range(n):
            s += (tl[i] - s) * cl[i]
            out[i] = s
        total = out
    fade = min(n, int(0.05 * FS))
    total[n - fade:] *= np.arange(fade)[::-1] / fade
    return total


# --- measurement ----------------------------------------------------------------------------

OCTAVES = [125, 250, 500, 1000, 2000, 4000, 8000, 16000]


def octave(x, fc):
    X = np.fft.rfft(x, 2 * len(x))
    f = np.fft.rfftfreq(2 * len(x), 1 / FS)
    lo, hi = fc / math.sqrt(2), fc * math.sqrt(2)
    # 4th-order Butterworth band edges, magnitude only
    mag = butter4_mag(f, lo, True) * butter4_mag(f, hi, False)
    return np.fft.irfft(X * mag)[: len(x)]


def edc_db(x):
    e = np.cumsum((x ** 2)[::-1])[::-1]
    return 10 * np.log10(e / e[0] + 1e-300)


def slope_time(edc, start, end):
    """Time per 60 dB from a line fitted between start and end dB of the decay curve."""
    i0 = np.argmax(edc <= start)
    i1 = np.argmax(edc <= end)
    if i1 <= i0:
        return float("nan")
    t = np.arange(i0, i1) / FS
    k = np.polyfit(t, edc[i0:i1], 1)[0]
    return -60.0 / k


def t30(x):
    return slope_time(edc_db(x), -5, -35)


def edt(x):
    return slope_time(edc_db(x), 0, -10)


def c80(x):
    i = int(0.08 * FS)
    return 10 * math.log10(np.sum(x[:i] ** 2) / np.sum(x[i:] ** 2))


# --- air absorption (ISO 9613-1), 20 C, 50 % RH, 101.325 kPa --------------------------------

def air_db_per_m(f, T=293.15, rh=50.0):
    T0, T01, pr = 293.15, 273.16, 1.0
    psat = 10 ** (-6.8346 * (T01 / T) ** 1.261 + 4.6151)
    h = rh * psat / pr
    fro = 24 + 4.04e4 * h * (0.02 + h) / (0.391 + h)
    frn = (T / T0) ** -0.5 * (9 + 280 * h * math.exp(-4.170 * ((T / T0) ** (-1 / 3) - 1)))
    a = 8.686 * f * f * (1.84e-11 * (T / T0) ** 0.5 + (T / T0) ** -2.5 * (
        0.01275 * math.exp(-2239.1 / T) / (fro + f * f / fro) + 0.1068 * math.exp(-3352 / T) / (frn + f * f / frn)))
    return a


def room_rt(f, rt_mid, volume):
    """Sabine with constant surface absorption fitted to rt_mid at 1 kHz, plus air (4mV)."""
    m = lambda ff: air_db_per_m(ff) / (10 * math.log10(math.e))  # intensity, nepers... 1/m
    A = 0.161 * volume / rt_mid - 4 * m(1000) * volume
    return 0.161 * volume / (A + 4 * m(f) * volume)


# --- 4. freeze and shimmer -------------------------------------------------------------------

def freeze_fluctuation(random_phase=True, tone=440.0, size=4096, hop=1024, seconds=3.0, seed=3):
    """A steady tone frozen; the RMS of its 20-300 Hz envelope fluctuation, in % of the mean."""
    n = int(seconds * FS)
    win = 0.5 - 0.5 * np.cos(2 * np.pi * np.arange(size) / size)
    x = np.sin(2 * np.pi * tone * np.arange(size) / FS) * win
    X = np.fft.rfft(x)
    mag = np.abs(X)
    ph = np.angle(X)
    k = np.arange(len(X))
    rng = np.random.default_rng(seed)
    out = np.zeros(n + size)
    pos = 0
    while pos + size < len(out):
        if random_phase:
            ph = ph + rng.random(len(X)) * 2 * np.pi
        else:
            ph = ph + 2 * np.pi * tone / FS * hop * np.ones(len(X))  # the tone's own advance
        frame = np.fft.irfft(mag * np.exp(1j * ph), size) * win
        out[pos:pos + size] += frame
        pos += hop
    y = out[size:n]
    env = np.abs(y + 1j * hilbert_im(y))
    E = np.fft.rfft(env - env.mean())
    f = np.fft.rfftfreq(len(env), 1 / FS)
    band = (f >= 20) & (f <= 300)
    fluct = np.sqrt(2 * np.sum(np.abs(E[band]) ** 2)) / len(env)
    return 100 * fluct / env.mean()


def hilbert_im(x):
    X = np.fft.fft(x)
    h = np.zeros(len(x))
    h[0] = 1
    h[1:(len(x) + 1) // 2] = 2
    if len(x) % 2 == 0:
        h[len(x) // 2] = 1
    return np.imag(np.fft.ifft(X * h))


def grain_power_dip(ratio=2.0, window_ms=40.0, equal_power=False):
    """Two heads, each grain window/|1-ratio| long, overlapping by half, on uncorrelated input."""
    g = window_ms / abs(1 - ratio)
    ph = np.linspace(0, 1, 1001)
    if equal_power:
        a, b = np.sin(np.pi * ph / 2), np.cos(np.pi * ph / 2)
    else:
        a, b = 0.5 - 0.5 * np.cos(np.pi * ph), 0.5 + 0.5 * np.cos(np.pi * ph)
    power = a ** 2 + b ** 2
    return 10 * math.log10(power.min()), 1000.0 / (g / 2)


RECIPES = {
    "Small Room": dict(length=0.8, decay=0.5, density=85, damping=45, lowDecay=1.0, highDecay=0.7, size=5, buildUp=25, early=1),
    "Drum Room": dict(length=1.0, decay=0.6, density=90, damping=30, lowDecay=0.9, highDecay=0.9, size=8, buildUp=30, early=1),
    "Concert Hall": dict(length=3.8, decay=2.2, density=90, damping=40, lowDecay=1.3, highDecay=0.65, size=28, buildUp=90, early=2),
    "Bright Hall": dict(length=3.2, decay=1.9, density=90, damping=15, lowDecay=1.0, highDecay=1.0, size=22, buildUp=80, early=2),
    "Cathedral": dict(length=6.0, decay=4.2, density=90, damping=45, lowDecay=1.4, highDecay=0.55, size=50, buildUp=180, early=2),
    "Vocal Plate": dict(length=2.6, decay=1.6, density=100, damping=20, lowDecay=0.6, highDecay=0.9, buildUp=8, early=3),
}
VOLUMES = {"Small Room": 5 * 3.75 * 2.25, "Drum Room": 8 * 6 * 3.6, "Concert Hall": 28 * 16.8 * 14,
           "Bright Hall": 22 * 13.2 * 11, "Cathedral": 50 * 30 * 25}


def main():
    print("1-2. Octave-band T30 and EDT/T30 of the generator, against a real space of the same")
    print("     1 kHz RT with ISO 9613-1 air absorption (20 C, 50 % RH) and its box's volume.\n")
    for name, r in RECIPES.items():
        x = generate(r, seed=7)
        rts = [t30(octave(x, fc)) for fc in OCTAVES]
        edts = [edt(octave(x, fc)) for fc in OCTAVES]
        mid = rts[3]
        print(f"{name}: T30 at 1 kHz {mid:.2f} s, C80 {c80(x):+.1f} dB")
        print("   octave      " + " ".join(f"{fc:>6}" for fc in OCTAVES))
        print("   T30 / 1k    " + " ".join(f"{v / mid:6.2f}" for v in rts))
        print("   EDT / T30   " + " ".join(f"{e / v:6.2f}" for e, v in zip(edts, rts)))
        if name in VOLUMES:
            ref = [room_rt(fc, mid, VOLUMES[name]) for fc in OCTAVES]
            print("   air-only    " + " ".join(f"{v / mid:6.2f}" for v in ref))
        tr = (rts[4] + rts[5]) / (rts[2] + rts[3])
        br = (rts[0] + rts[1]) / (rts[2] + rts[3])
        print(f"   bass ratio {br:.2f}, treble ratio {tr:.2f}\n")

    print("Air absorption, dB per second of travel (343 m):")
    for fc in [2000, 4000, 8000, 12000, 16000]:
        print(f"   {fc:>5} Hz  {air_db_per_m(fc) * SPEED:6.1f} dB/s")

    print("\n3. Early pattern: count in the first 80 ms, gaps, and the comb ripple of the")
    print("   reflections alone (std of the 200 Hz-8 kHz magnitude in dB).")
    for name, early, size in [("Small Room", 1, 5), ("Drum Room", 1, 8), ("Concert Hall", 2, 28), ("Cathedral", 2, 50)]:
        pat = early_pattern(early, size)
        ir = np.zeros(int(0.2 * FS))
        ir[0] = 1.0
        for sec, g in pat:
            i = int(round(sec * FS))
            if i < len(ir):
                ir[i] += 3.0 * g
        H = 20 * np.log10(np.abs(np.fft.rfft(ir, 1 << 16)) + 1e-12)
        f = np.fft.rfftfreq(1 << 16, 1 / FS)
        band = (f > 200) & (f < 8000)
        within = [s for s, _ in pat if s < 0.08]
        print(f"   {name}: {len(pat)} reflections, {len(within)} by 80 ms, first {pat[0][0] * 1000:.1f} ms, "
              f"strongest {max(g for _, g in pat) * 3:.2f} x direct-level units, ripple {np.std(H[band]):.1f} dB")

    print("\n4. Freeze: 440 Hz tone, envelope fluctuation 20-300 Hz (% of mean)")
    print(f"   random phase per hop (today), 4096/1024: {freeze_fluctuation(True):5.1f} %")
    print(f"   random phase, 8192/2048 frame:           {freeze_fluctuation(True, size=8192, hop=2048):5.1f} %")
    print(f"   random phase, 16384/4096 frame:          {freeze_fluctuation(True, size=16384, hop=4096):5.1f} %")
    print(f"   phase advanced by the bin's frequency:   {freeze_fluctuation(False):5.1f} %")
    dip, rate = grain_power_dip()
    dip2, _ = grain_power_dip(equal_power=True)
    print(f"\n   Shimmer octave up: grain crossfade power dip {dip:.1f} dB at {rate:.0f} Hz (raised cosine);"
          f" equal-power crossfade {dip2:.1f} dB")
    # Four raised-cosine heads at a quarter grain apart: amplitude sum and power sum both flat.
    ph = np.linspace(0, 1, 4001)[:-1]
    heads = [np.sin(np.pi * ((ph + k / 4) % 1)) ** 2 for k in range(4)]
    amp, pw = sum(heads), sum(h ** 2 for h in heads)
    print(f"   four heads, a quarter apart: amplitude sum {amp.min():.3f}-{amp.max():.3f},"
          f" power ripple {10 * math.log10(pw.max() / pw.min()):.3f} dB")


if __name__ == "__main__":
    main()
