# Soul FIR design model (docs/phase6-design/fir.md). Run: python fir-model.py (a few minutes).
# Reuses round 2's port of the engine's framing (docs/research/phase6/sound/fir-sound-model.py: sqrt-Hann, hop N/4,
# calibrated levels) and its Subtract rule (decision-directed Wiener, frequency smoothing, floor, release).
# Part 1, S2: the a priori SNR's time constant floored at 7 frames, at 4096, 8192, 16384 and 32768 points (round 2
#   ran 1024 and 4096 only). White noise at -40 dB rms with its true profile, the defaults (Reduction -18,
#   Smoothing 35 %, Release 80 ms): residual, and isolated chirps per second after Reduce artifacts; a 1 kHz
#   tone at -60, -56, -50 dBFS in it: its steady gain and its onset. Also the floor capped at 150, 200, 300 ms.
# Part 2, FIR-7: the log-spectral amplitude rule (Ephraim and Malah 1985) in place of Wiener, with today's
#   and S2's smoothing, at 4096: the same figures.
import math, os
import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
path = os.path.join(HERE, "..", "research", "phase6", "sound", "fir-sound-model.py")
src = open(path, encoding="utf-8").read().split("# ---------------------------------------------------------------- 1. Subtract")[0]
ns = {}
exec(compile(src, path, "exec"), ns)
Frames, tc, db, fs = ns["Frames"], ns["tc"], ns["db"], ns["fs"]
rng = np.random.default_rng(11)


def expint_e1(x):
    """E1(x) for x > 0: series below 1, continued fraction above (numpy only)."""
    x = np.asarray(x, dtype=float)
    out = np.empty_like(x)
    small = x < 1.0
    xs = np.maximum(x[small], 1e-30)
    s = np.zeros_like(xs); term = np.ones_like(xs)
    for k in range(1, 40):
        term = term * (-xs) / k
        s += term / k
    out[small] = -0.5772156649015329 - np.log(xs) - s
    xl = x[~small]
    f = np.zeros_like(xl)
    for k in range(60, 0, -1):
        f = k / (1.0 + k / (xl + f))
    out[~small] = np.exp(-xl) / (xl + f)
    return out


def subtract(fr, X, noisePower, smoothing=0.35, reduction=-18.0, release_ms=80.0, tau_ms=None, rule="wiener"):
    halfWidth = min(32, int(round(smoothing * 100.0 / (fs / fr.n))))
    if tau_ms is None:
        tau_ms = 10 + 190 * smoothing
    dd = math.exp(-(fr.hop / fs) / (0.001 * tau_ms))
    hopRate = fs / fr.hop
    rel = tc(release_ms, hopRate); floor = 10 ** (reduction / 20)
    P = np.abs(X) ** 2 * fr.powerScale
    gain = np.ones(fr.bins); prior_snr = np.zeros(fr.bins); G = np.empty(P.shape)
    c = np.cumsum(np.pad(P, ((0, 0), (1, 0))), axis=1)
    k = np.arange(fr.bins); lo = np.maximum(0, k - halfWidth); hi = np.minimum(fr.bins - 1, k + halfWidth)
    S = (c[:, hi + 1] - c[:, lo]) / (hi - lo + 1)
    for t in range(len(P)):
        post = S[t] / noisePower
        prior = dd * gain * gain * prior_snr + (1 - dd) * np.maximum(post - 1, 0)
        prior_snr = post
        if rule == "wiener":
            v = prior / (1 + prior)
        else:
            vv = np.maximum(prior / (1 + prior) * post, 1e-8)
            v = np.minimum(1.0, prior / (1 + prior) * np.exp(0.5 * expint_e1(vv)))
        v = np.maximum(floor, v)
        down = v < gain; v[down] = gain[down] + (v[down] - gain[down]) * rel
        gain = v; G[t] = v
    return G, dd


def figures(n, label, tau, rule="wiener"):
    fr = Frames(n); hopRate = fs / fr.hop
    x = 10 ** (-40 / 20) * rng.standard_normal(int(10 * fs))
    X = fr.analyse(x)
    noisePower = 10 ** (-40 / 10)
    G, dd = subtract(fr, X, noisePower, tau_ms=tau, rule=rule)
    skip = 20
    Gs = G.copy(); Gs[:, 1:-1] = 0.25 * G[:, :-2] + 0.5 * G[:, 1:-1] + 0.25 * G[:, 2:]
    os_ = 20 * np.log10(Gs[skip:]) > -18 + 10
    iso = os_[1:-1] & ~os_[:-2] & ~os_[2:]
    resid = db(np.mean(np.abs(X[skip:] * Gs[skip:]) ** 2)) - db(np.mean(np.abs(X[skip:]) ** 2))
    chirps = iso.sum() / (len(G) - skip - 2) * hopRate
    t = np.arange(len(x)) / fs
    kb = int(round(1000 * fr.n / fs)); fb = kb * fs / fr.n
    tones = []
    for amp in (-60.0, -56.0, -50.0):
        burst = np.where((t > 4.0) & (t < 6.0), 10 ** (amp / 20), 0.0) * np.sin(2 * np.pi * fb * t)
        Gb, _ = subtract(fr, fr.analyse(x + burst), noisePower, tau_ms=tau, rule=rule)
        centres = (np.arange(len(Gb)) * fr.hop + fr.n) / fs
        on = np.nonzero(centres > 4.0)[0][0]
        gk = 20 * np.log10(Gb[:, kb])
        steady = gk[on + int(0.6 * hopRate):on + int(1.4 * hopRate)].mean()
        within = np.nonzero(gk[on:] > steady - 1)[0]
        tones.append((steady, within[0] * fr.hop / fs * 1000))
    tau_used = -(fr.hop / fs) / math.log(dd) * 1000
    print(f"   {n:5d} {label:24s} tau {tau_used:6.1f} ms (weight {dd:.3f}): residual {resid:6.2f} dB, chirps {chirps:5.1f}/s | "
          + ", ".join(f"{a:.0f} dBFS {s:6.2f} dB in {m:4.0f} ms" for a, (s, m) in zip((-60, -56, -50), tones)))


def frames7(n):
    return 7 * (n // 4) / fs * 1000


def part1():
    print("Part 1. S2: Subtract's a priori SNR, today against a floor of 7 frames (and 7 frames capped at 150, 200 and 300 ms; S2 uses 200)")
    for n in (4096, 8192, 16384, 32768):
        figures(n, "today (76.5 ms)", None)
        figures(n, "7 frames", max(76.5, frames7(n)))
        if frames7(n) > 200:
            for cap in (150.0, 200.0, 300.0):
                if frames7(n) > cap:
                    figures(n, f"7 frames, cap {cap:.0f} ms", min(cap, frames7(n)))


def part2():
    print("\nPart 2. FIR-7: log-spectral amplitude in place of Wiener, at 4096")
    figures(4096, "LSA, today's smoothing", None, rule="lsa")
    figures(4096, "LSA, 7 frames", frames7(4096), rule="lsa")


if __name__ == "__main__":
    part1(); part2()
