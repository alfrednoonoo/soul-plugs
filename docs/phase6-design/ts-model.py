# Soul TS design model (docs/phase6-design/ts.md). Run: python ts-model.py
# Reuses round 2's port of TsDsp::gainDbFor (docs/research/phase6/sound/ts-sound-model.py) and adds:
# Part 1, S1: a negative Sustain, candidates A and B, with TS-1's 25 ms hold (revision 2 has both).
#   A: the cut may let go no faster than the level falls (Length and Contour keep their meaning).
#   B: the cut follows the decay down and is held: cut = max(raw, cut), where raw is today's depth (peak
#      memory - fast follower) without the window; at the next hit it lets go to raw over 1 ms.
#   Both: once the level has grown 6 dB over its lowest point since the hit (a sound coming in without a
#   hit), the cut lets go over Length (A: at |Sustain| per Length; B: the whole cut over Length).
#   a. the review's tom (110 Hz, 60 dB in 0.8 s), Sustain -12 dB, Length 60, 180, 300 ms, each Contour;
#   b. Room tame (Sustain -8, Length 300): a snare hit with a room tail 40 dB in 0.5 s, the tail's level;
#   c. B's risk: a tom, then a pad that fades in over 200 ms without a hit: how long the pad stays cut.
# Part 2, S2: Attack focus, out = g_rest x (x + (g_att - 1) HP1(x)); the bass under four kicks at Attack +12,
#   focus Off, 120, 200 Hz.
# Part 3, S3: the Clip curves. Today: a quadratic knee from -6 dBFS, flat from +3.5 dBFS. Soft: the cubic
#   y = k + (1 - k)(1 - (1 - t)^3), t = (a - k) / (3(1 - k)), flat from +6 dBFS. Output and THD of a 1 kHz
#   sine at peaks of 0, +3 and +6 dBFS; the slope at both ends.
# Part 4, TS-1: does Speed still read as set with the 25 ms hold? The attack boost's width at half height on
#   the kick, Speed 2, 8 and 30 ms.
import contextlib, importlib.util, io, math, os
import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location("tsm", os.path.join(HERE, "..", "research", "phase6", "sound", "ts-sound-model.py"))
tsm = importlib.util.module_from_spec(spec)
with contextlib.redirect_stdout(io.StringIO()):
    spec.loader.exec_module(tsm)
fs = tsm.fs
coef = tsm.coef


def gains(x, attack_db=0.0, sustain_db=0.0, speed=8.0, length=180.0, sens=0.6, dead=1.0, contour="medium",
          hold_ms=25.0, mode="today"):
    """mode: today (revision 1's sustain), A or B. hold_ms: TS-1's hold (0 = revision 1)."""
    env_rel, fa, fr, sa, sr = coef(10.0), coef(0.1), coef(20.0), coef(speed), coef(20.0)
    peak_fall = 6.0 / fs
    L = max(1.0, length * 1e-3 * fs)
    span = 12.0 - 9.0 * sens
    hold = int(round(hold_ms * 1e-3 * fs))
    letgo = 1.0 / (0.001 * fs)
    env = 0.0; cut = 0.0; fast = slow = peak = last_fast = -200.0; since = 0; held_left = 0; prev = 0.0
    trough = 200.0; grow_db = 6.0
    g = np.zeros(len(x))
    for i, v in enumerate(np.abs(x)):
        if v > env:
            env = v; held_left = hold
        elif held_left > 0:
            held_left -= 1
        else:
            env += (v - env) * env_rel
        level = 20 * math.log10(max(env, 1e-10))
        fast += (fa if level > fast else fr) * (level - fast)
        slow += (sa if level > slow else sr) * (level - slow)
        peak = max(level, peak - peak_fall)
        floor = min(max((level + 90.0) / 10.0, 0.0), 1.0)
        a = min(max((fast - slow - dead) / span, 0.0), 1.0) * floor
        since = 0 if a > 0 else since + 1
        trough = fast if a > 0 else min(trough, fast)
        growing = fast > trough + grow_db
        raw = min(max((peak - fast - dead) / span, 0.0), 1.0) * floor
        u = min(1.0, since / L)
        w = (math.exp(-5 * u) * (1 - u) if contour == "sharp" else (0.5 + 0.5 * math.cos(math.pi * u) if contour == "smooth" else 1 - u)) if u < 1 else 0.0
        if mode == "B" and sustain_db < 0.0:
            if a > 0.0:
                cut = max(raw, cut - letgo)
            elif growing:
                cut = max(0.0, cut - 1.0 / L)
            else:
                cut = max(raw, cut)
            s = cut
        else:
            s = raw * w
        gi = attack_db * a + sustain_db * s
        if mode == "A" and sustain_db < 0.0 and i > 0 and since > 0:
            gi = min(gi, prev + (abs(sustain_db) / L if growing else max(0.0, last_fast - fast)))
        g[i] = gi; prev = gi; last_fast = fast
    return g


n = int(1.2 * fs); at = int(0.1 * fs)
t = np.arange(n) / fs


def part1():
    print("Part 1a. S1 on the tom (110 Hz, 60 dB in 0.8 s), Sustain -12 dB, with TS-1's hold")
    print("   output re the hit at 50, 100, 150, 200, 300, 400 ms; then the largest change over 20 ms from 30 ms on (tom alone -1.50)")
    tom = np.zeros(n); tt = t[at:] - t[at]
    tom[at:] = 0.5 * np.sin(2 * np.pi * 110 * tt) * 10 ** (-60 * tt / 0.8 / 20)
    for length in (60.0, 180.0, 300.0):
        for contour in ("sharp", "medium", "smooth"):
            for mode in ("today", "A", "B"):
                if mode == "B" and contour != "medium":
                    continue
                gs = gains(tom, sustain_db=-12.0, length=length, contour=contour, mode=mode)
                row = [-60 * ms / 800 + gs[at + int(ms * 1e-3 * fs)] for ms in (50, 100, 150, 200, 300, 400)]
                env = (-60 * tt / 0.8 + gs[at:])[int(0.03 * fs):int(0.75 * fs)]
                step = int(0.02 * fs)
                worst = np.max(env[step:] - env[:-step])
                name = f"{mode:5s}" + (f" {contour:6s}" if mode != "B" else " (any) ")
                print(f"   Length {length:3.0f} {name} " + " ".join(f"{v:6.1f}" for v in row) + f"   {worst:+.2f} dB")

    print("\nPart 1b. Room tame (Sustain -8, Length 300 ms): a snare with a room tail (40 dB in 0.5 s, from -12 dB)")
    rng = np.random.default_rng(5)
    x = np.zeros(n); tt = t[at:] - t[at]
    tail_db = -12.0 - 40.0 * tt / 0.5
    x[at:] = rng.standard_normal(len(tt)) * (0.5 * np.exp(-tt / 0.004) + 0.5 * 10 ** (tail_db / 20))
    for mode in ("today", "A", "B"):
        gs = gains(x, sustain_db=-8.0, length=300.0, mode=mode)
        row = [tail_db[int(ms * 1e-3 * fs)] + gs[at + int(ms * 1e-3 * fs)] for ms in (50, 100, 200, 300, 400, 500)]
        print(f"   {mode:5s} tail at 50, 100, 200, 300, 400, 500 ms: " + " ".join(f"{v:6.1f}" for v in row) + " dB")

    print("\nPart 1c. B's risk: a tom, then a pad fading in over 200 ms from 500 ms (no hit), Sustain -12, Length 180")
    tom = np.zeros(n); tt = t[at:] - t[at]
    tom[at:] = 0.5 * np.sin(2 * np.pi * 110 * tt) * 10 ** (-60 * tt / 0.8 / 20)
    pad = 0.1 * np.sin(2 * np.pi * 220 * t) * np.clip((t - 0.5) / 0.2, 0.0, 1.0)
    for mode in ("today", "A", "B"):
        gs = gains(tom + pad, sustain_db=-12.0, mode=mode)
        row = [gs[int(ms * 1e-3 * fs)] for ms in (550, 700, 800, 900, 1000, 1150)]
        print(f"   {mode:5s} gain at 550, 700, 800, 900, 1000, 1150 ms: " + " ".join(f"{v:6.1f}" for v in row) + " dB")


def part2():
    print("\nPart 2. S2: Attack focus; four kicks over a 70 Hz bass, Attack +12 dB")
    hits = np.zeros(n)
    for j in range(4):
        kk, _ = tsm.kick(n, at + j * int(0.12 * fs), 0.25)
        hits += kk
    bass = 0.3 * np.sin(2 * np.pi * 70 * t)
    g = 10 ** (gains(hits + bass, attack_db=12.0, hold_ms=25.0) / 20)
    for name, f in (("Off", None), ("120 Hz", 120.0), ("200 Hz", 200.0)):
        yb = bass * g if f is None else bass + (g - 1) * tsm.hp1(bass, f, 1)
        m = int(0.48 * fs)
        Y = np.abs(np.fft.rfft(yb[at:at + m] * np.hanning(m), 1 << 16)) ** 2
        fr = np.fft.rfftfreq(1 << 16, 1 / fs)
        k1, _ = tsm.kick(n, at, 0.25)
        yk = k1 * g if f is None else k1 + (g - 1) * tsm.hp1(k1, f, 1)
        click = 10 * math.log10(tsm.band_energy(yk, 2000, at, at + int(0.005 * fs)) / tsm.band_energy(k1, 2000, at, at + int(0.005 * fs)))
        print(f"   focus {name:7s}: bass over 200 Hz re the note {10*math.log10(Y[fr > 200].sum() / Y[(fr > 60) & (fr < 80)].sum()):6.1f} dB,"
              f" kick click over 2 kHz {click:+5.1f} dB")


K = 10 ** (-6 / 20)


def clip_today(a):
    span = 2 * (1 - K)
    return a if a <= K else (a - (a - K) ** 2 / (2 * span) if a < K + span else 1.0)


def clip_soft(a):
    h = 3 * (1 - K)
    if a <= K:
        return a
    if a >= K + h:
        return 1.0
    u = (a - K) / h
    return K + (1 - K) * (1 - (1 - u) ** 3)


def part3():
    print("\nPart 3. S3: Clip curves")
    print(f"   today flat from {20*math.log10(K + 2*(1-K)):+.2f} dBFS; soft flat from {20*math.log10(K + 3*(1-K)):+.2f} dBFS")
    for name, c in (("today", clip_today), ("soft", clip_soft)):
        e = 1e-7
        lo = (c(K + e) - c(K - e)) / (2 * e)
        print(f"   {name:5s} slope just under/over the knee {lo:.4f}; output at input 0, +3, +6 dBFS: "
              + ", ".join(f"{20*math.log10(c(10 ** (d / 20))):+.2f}" for d in (0, 3, 6)) + " dBFS")
    m = 4800
    for pk in (0.0, 3.0, 6.0):
        x = 10 ** (pk / 20) * np.sin(2 * np.pi * 1000 * np.arange(m) / fs)
        cells = []
        for c in (clip_today, clip_soft):
            y = np.sign(x) * np.array([c(abs(v)) for v in x])
            Y = np.abs(np.fft.rfft(y * np.hanning(m))) ** 2
            f = np.fft.rfftfreq(m, 1 / fs)
            fund = Y[(f > 900) & (f < 1100)].sum()
            cells.append(10 * math.log10((Y.sum() - fund) / fund))
        print(f"   1 kHz sine peaking at {pk:+.0f} dBFS: THD today {cells[0]:6.1f} dB, soft {cells[1]:6.1f} dB")
    N = 48000
    for pk in (3.0, 4.5, 6.0):
        x = 10 ** (pk / 20) * np.sin(2 * np.pi * 500 * np.arange(N) / fs)
        cells = []
        for c in (clip_today, clip_soft):
            y = np.sign(x) * np.array([c(abs(v)) for v in x])
            Y = np.abs(np.fft.rfft(y * np.blackman(N))) ** 2
            f = np.fft.rfftfreq(N, 1 / fs)
            cells.append(10 * math.log10(Y[f > 3250].sum() / Y[(f > 450) & (f < 550)].sum()))
        print(f"   500 Hz sine peaking at {pk:+.1f} dBFS, harmonics from the 7th up: today {cells[0]:6.1f} dB, soft {cells[1]:6.1f} dB")


def part4():
    print("\nPart 4. TS-1: the attack boost's width at half height on the kick (Attack +12), without and with the hold")
    k, _ = tsm.kick(n, at)
    for speed in (2.0, 8.0, 30.0):
        cells = []
        for hold in (0.0, 25.0):
            g = gains(k, attack_db=12.0, speed=speed, hold_ms=hold)
            half = g.max() / 2
            above = np.nonzero(g[at:] >= half)[0]
            cells.append((above[-1] - above[0]) / fs * 1e3)
        print(f"   Speed {speed:4.0f} ms: width {cells[0]:5.1f} ms today, {cells[1]:5.1f} ms with the hold")


if __name__ == "__main__":
    part1(); part2(); part3(); part4()
