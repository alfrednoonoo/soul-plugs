# Soul Verb design model (docs/phase6-design/verb.md). Run: python verb-model.py (about a minute)
# Uses the round-2 generator replica, docs/research/phase6/sound/verb-sound-model.py.
# Part 1: P6-VERB-S1, the Air pass. The finished generator output through an STFT (1024 points at
#         48 kHz, hop 256, Hann analysis and synthesis, normalised overlap-add), each bin of the frame
#         centred at t multiplied by 10^(-Air * c * alpha(f) * t / 20), alpha from ISO 9613-1 (20 C,
#         50 % RH). Octave-band T30 against 1 kHz at Air 0, 50 and 100 %, and the round-2 "with air" row.
# Part 2: what Air does to the level: the IR's energy under pink weighting (as Equal loudness reads it),
#         against Air 0.
# Part 3: P6-VERB-S3, the shimmer shifter at ratio 2 (an octave up), grain 40 ms: two heads (today)
#         against four, on white noise (a diffuse tail: the heads are uncorrelated) and on sines. The
#         output's level against the input, and its ripple (the short-term level's peak-to-peak, dB).
import importlib.util, math, os
import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location(
    "vsm", os.path.join(HERE, "..", "research", "phase6", "sound", "verb-sound-model.py"))
vsm = importlib.util.module_from_spec(spec); spec.loader.exec_module(vsm)
FS = vsm.FS

RECIPES = {
    "Concert Hall": dict(length=3.8, decay=2.2, density=90, damping=40, spread=100, lowDecay=1.3, highDecay=0.65, size=28, buildUp=90, early=2),
    "Cathedral": dict(length=6.0, decay=4.2, density=90, damping=45, spread=100, lowDecay=1.4, highDecay=0.55, size=50, buildUp=180, early=2),
    "Bright Hall": dict(length=3.2, decay=1.9, density=90, damping=15, spread=100, lowDecay=1.0, highDecay=1.0, size=22, buildUp=80, early=2),
    "Small Room": dict(length=0.8, decay=0.5, density=85, damping=45, spread=90, lowDecay=1.0, highDecay=0.7, size=5, buildUp=25, early=1),
}

def air_pass(x, amount, size=1024, hop=256):
    if amount == 0:
        return x.copy()
    w = np.hanning(size + 1)[:size]
    f = np.fft.rfftfreq(size, 1 / FS)
    rate = np.array([vsm.air_db_per_m(ff) for ff in f]) * vsm.SPEED * amount  # dB per second
    pad = np.concatenate([np.zeros(size), x, np.zeros(size)])
    out = np.zeros_like(pad); norm = np.zeros_like(pad)
    for start in range(0, len(pad) - size, hop):
        t = (start + size / 2 - size) / FS          # the frame's centre, in the IR's time
        g = 10 ** (-rate * max(t, 0.0) / 20)
        out[start:start + size] += np.fft.irfft(np.fft.rfft(pad[start:start + size] * w) * g, size) * w
        norm[start:start + size] += w * w
    out = np.where(norm > 1e-9, out / np.maximum(norm, 1e-9), 0.0)
    return out[size:size + len(x)]

def pink_energy(x):
    X = np.abs(np.fft.rfft(x)) ** 2; f = np.fft.rfftfreq(len(x), 1 / FS)
    band = (f >= 20) & (f <= 20000)
    return np.sum(X[band] / f[band])

def octave_brick(x, fc):
    # Brick-wall octave bands: round 2's Butterworth bands let the slower 8 kHz octave leak into the
    # 16 kHz one's late decay, which overstates its T30 once the top decays fast.
    X = np.fft.rfft(x, 2 * len(x)); f = np.fft.rfftfreq(2 * len(x), 1 / FS)
    return np.fft.irfft(X * ((f >= fc / math.sqrt(2)) & (f < fc * math.sqrt(2))))[: len(x)]

def part1_2():
    print("Part 1. Octave-band T30 against 1 kHz (brick-wall bands); Part 2: pink-weighted energy against Air 0 (dB)")
    for name, r in RECIPES.items():
        x = vsm.generate(r, seed=7)
        e0 = pink_energy(x)
        rows = []
        for amount in (0.0, 0.5, 1.0):
            y = air_pass(x, amount)
            ts = [vsm.t30(octave_brick(y, fc)) for fc in vsm.OCTAVES]
            k = ts[3]
            rows.append((amount, [t / k for t in ts], ts[3], 10 * math.log10(pink_energy(y) / e0)))
        print(f"  {name}")
        for amount, ratios, t1k, de in rows:
            print(f"    Air {amount * 100:3.0f} %: " + " ".join(f"{v:5.2f}" for v in ratios)
                  + f"   (1 kHz T30 {t1k:4.2f} s, level {de:+.2f} dB)")
        vol = math.prod(vsm.box(r["early"], r["size"])[0])
        real = [vsm.room_rt(fc, rows[0][2], vol) for fc in vsm.OCTAVES]
        print("    round 2's 'with air': " + " ".join(f"{v / real[3]:5.2f}" for v in real))
    print("    octaves: " + " ".join(f"{fc:>5}" for fc in vsm.OCTAVES))

GRAIN = 0.04 * FS

def heads_out(x, heads, ratio=2.0):
    """Each head's read and its position in its grain (0..1)."""
    n = len(x); t = np.arange(n); out = []
    for i in range(heads):
        ph = (t * (1 - ratio) / GRAIN + i / heads) % 1.0     # ratio 2: the delay falls one sample a sample
        pos = t - (ph * GRAIN + 2)
        i0 = np.floor(pos).astype(int); fr = pos - i0
        valid = i0 >= 0
        a = np.where(valid, x[np.clip(i0, 0, n - 1)], 0.0); b = np.where(valid, x[np.clip(i0 + 1, 0, n - 1)], 0.0)
        out.append((a + (b - a) * fr, ph))
    return out

def shift_plain(x, heads, gain):
    return sum(gain * np.sin(math.pi * ph) ** 2 * h for h, ph in heads_out(x, heads))

def shift_adaptive(x, tau_ms=5.0):
    """Two heads; the crossfade's law follows the heads' correlation rho, so the power is constant:
    the leaving head has a = cos(pi/2 * u), the arriving one b = -rho a + sqrt(1 - a^2 (1 - rho^2)).
    rho = 1 gives today's amplitude-complementary fade, rho = 0 an equal-power one."""
    (h0, p0), (h1, p1) = heads_out(x, 2)
    k = 1 - math.exp(-1 / (tau_ms * 1e-3 * FS))
    sxy = sxx = syy = 0.0
    y = np.empty(len(x))
    for i in range(len(x)):
        # the head nearer its grain's centre leads; u runs 0..1 over the half grain the other one fades in
        lead, other, pl = (h0[i], h1[i], p0[i]) if abs(p0[i] - 0.5) < abs(p1[i] - 0.5) else (h1[i], h0[i], p1[i])
        sxy += k * (lead * other - sxy); sxx += k * (lead * lead - sxx); syy += k * (other * other - syy)
        rho = max(-1.0, min(1.0, sxy / math.sqrt(sxx * syy + 1e-30)))
        u = 2 * abs(pl - 0.5)                                   # 0 at the lead's centre, 1 at its edge
        a = math.cos(0.5 * math.pi * u)
        b = -rho * a + math.sqrt(max(0.0, 1 - a * a * (1 - rho * rho)))
        y[i] = a * lead + b * other
    return y

def folded(y, x, skip):
    """Level against the input, and the ripple of the mean power folded over the crossing period."""
    period = int(GRAIN / 2)
    seg = y[skip:]; m = (len(seg) // period) * period
    prof = np.mean((seg[:m] ** 2).reshape(-1, period), axis=0)
    prof = np.convolve(np.concatenate([prof, prof[:48]]), np.ones(48) / 48, mode="valid")[:period]
    lvl = 10 * math.log10(np.mean(seg ** 2) / np.mean(x[skip:] ** 2))
    return lvl, 10 * math.log10(prof.max() / prof.min())

def part3():
    print("\nPart 3. Shimmer shifter, ratio 2, grain 40 ms: level against the input (dB) / the power's ripple over a crossing")
    print("  (the mean power folded over the 20 ms crossing period, peak to peak, dB)")
    rng = np.random.default_rng(4); n = int(FS * 2.0); skip = int(0.1 * FS)
    noise = rng.standard_normal(n)
    tests = {"noise": noise}
    tests.update({f"{int(f)} Hz": np.sin(2 * math.pi * f * np.arange(n) / FS) for f in (110.0, 220.0, 440.0, 1000.0, 3000.0)})
    variants = (("two heads, today", lambda s: shift_plain(s, 2, 1.0)),
                ("four heads, gain 1/sqrt 2", lambda s: shift_plain(s, 4, 1 / math.sqrt(2))),
                ("two heads, correlation fade", shift_adaptive))
    for label, fn in variants:
        cells = []
        for name, s in tests.items():
            l, r = folded(fn(s), s, skip)
            cells.append(f"{name} {l:+6.2f}/{r:5.2f}")
        print(f"  {label:28s}: " + " | ".join(cells))

if __name__ == "__main__":
    part1_2(); part3()
