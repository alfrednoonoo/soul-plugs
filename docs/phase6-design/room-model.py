# Soul Room design model (docs/phase6-design/room.md). Run: python room-model.py
# Uses the round-2 model, docs/research/phase6/sound/room-sound-model.py (its 16 lines, damping one-pole,
# and the linear and Lagrange reads' mean loss with a sweeping fraction).
# Part 1: the target. Today's tone at 48 kHz, Normal, Mod 25 % (the default case): T60 / Decay at 4, 8,
#         12 and 16 kHz for Damping 0 to 100 %. Revision 1 makes this the tone at every rate and Quality.
# Part 2: revision 1. All-pass reads (no loss), and each line's damping one-pole designed from the target
#         in hertz: its coefficient is chosen so the line's T60 at 8 kHz equals the target's, whatever
#         the rate. How close it lands at 4, 12 and 16 kHz, at 44.1 to 192 kHz; and High's Lagrange read,
#         whose small loss is counted in (the one-pole is fitted to the target less that loss).
# Part 3: the all-pass read inside a moving delay. A 1 kHz and an 8 kHz sine read through a line whose
#         delay moves as Room's Mod 25 % (7.2 samples at 48 kHz, 1.28 Hz, the fastest line) and as a Size
#         move (the delay sliding 0.2 samples per sample): error against an exact fractional delay, for a
#         linear read, a first-order all-pass read (fraction kept in [0.5, 1.5)), and the all-pass taking
#         over from a linear read mid-way.
import importlib.util, math, os
import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location(
    "rsm", os.path.join(HERE, "..", "research", "phase6", "sound", "room-sound-model.py"))
rsm = importlib.util.module_from_spec(spec); spec.loader.exec_module(rsm)

DECAY, SIZE = 1.8, 0.55
FREQS = [4000, 8000, 12000, 16000]

def target(f, damping):
    return rsm.loop_t60(f, 48000, DECAY, damping, SIZE, rsm.linear_interp_loss_db(f, 48000)) / DECAY

def one_pole_b(m, w):
    """The one-pole low-pass (1 - b) / (1 - b z^-1) with |H(w)| = m, 0 < m <= 1."""
    if m >= 1.0:
        return 0.0
    # (1 - b)^2 = m^2 (1 - 2 b cos w + b^2)  ->  (1 - m^2) b^2 - 2 (1 - m^2 cos w) b + (1 - m^2) = 0
    A = 1 - m * m; B = -2 * (1 - m * m * math.cos(w))
    disc = B * B - 4 * A * A
    return (-B - math.sqrt(max(disc, 0.0))) / (2 * A)

def revision1_t60(f, fs, damping, extra_loss=lambda f, fs: 0.0):
    t8 = DECAY * target(8000, damping)
    rates = []
    for ms in rsm.LINE_MS:
        d = round(ms * rsm.size_scale(SIZE) * fs / 1000)
        g = 10 ** (-3 * d / (fs * DECAY))
        # the one-pole's gain at 8 kHz per pass, so this line rings t8 there (less the read's own loss)
        want = 10 ** (-3 * d / (fs * t8)) / g * 10 ** (extra_loss(8000, fs) / 20)
        w8 = 2 * math.pi * 8000 / fs
        b = one_pole_b(min(want, 1.0), w8)
        w = 2 * math.pi * f / fs
        mag = g * (1 - b) / abs(1 - b * complex(math.cos(w), -math.sin(w)))
        rates.append((-20 * math.log10(mag) + extra_loss(f, fs)) / (d / fs))
    return 60.0 / (sum(rates) / len(rates)) / DECAY

def mag1(b, w):
    return (1 - b) / abs(1 - b * complex(math.cos(w), -math.sin(w)))

def two_pole_fit(m8, m16, w8, w16):
    """Two one-poles in cascade, b1 and b2, so |H(8k)| = m8 and |H(16k)| = m16 (b2 >= 0)."""
    def b1_for(b2):
        return one_pole_b(min(1.0, m8 / mag1(b2, w8)), w8)
    lo, hi = 0.0, 0.95
    if mag1(b1_for(0.0), w16) <= m16:
        return b1_for(0.0), 0.0          # one pole is already dark enough at 16 kHz
    for _ in range(60):
        mid = 0.5 * (lo + hi)
        b1 = b1_for(mid)
        if mag1(b1, w16) * mag1(mid, w16) > m16:
            lo = mid
        else:
            hi = mid
    return b1_for(hi), hi

def revision1_two_t60(f, fs, damping, extra_loss=lambda f, fs: 0.0):
    t8 = DECAY * target(8000, damping); t16 = DECAY * target(16000, damping)
    rates = []
    for ms in rsm.LINE_MS:
        d = round(ms * rsm.size_scale(SIZE) * fs / 1000)
        g = 10 ** (-3 * d / (fs * DECAY))
        m8 = 10 ** (-3 * d / (fs * t8)) / g * 10 ** (extra_loss(8000, fs) / 20)
        m16 = 10 ** (-3 * d / (fs * t16)) / g * 10 ** (extra_loss(16000, fs) / 20)
        b1, b2 = two_pole_fit(min(m8, 1.0), min(m16, 1.0), 2 * math.pi * 8000 / fs, 2 * math.pi * 16000 / fs)
        w = 2 * math.pi * f / fs
        mag = g * mag1(b1, w) * mag1(b2, w)
        rates.append((-20 * math.log10(mag) + extra_loss(f, fs)) / (d / fs))
    return 60.0 / (sum(rates) / len(rates)) / DECAY

def blend_mag(c, w):
    # (1 - c) + c z^-1: the linear read's own shape, at a fixed fraction c (0..0.5)
    return math.sqrt(max(0.0, 1 - 2 * c * (1 - c) * (1 - math.cos(w))))

def blend_fit(m8, m16, w8, w16):
    """A two-tap blend c and a one-pole b so |H(8k)| = m8 and |H(16k)| = m16."""
    def b_for(c):
        return one_pole_b(min(1.0, m8 / blend_mag(c, w8)), w8)
    if blend_mag(0.0, w16) * mag1(b_for(0.0), w16) <= m16:
        return 0.0, b_for(0.0)
    lo, hi = 0.0, 0.5
    for _ in range(60):
        mid = 0.5 * (lo + hi)
        if blend_mag(mid, w16) * mag1(b_for(mid), w16) > m16:
            lo = mid
        else:
            hi = mid
    return hi, b_for(hi)

def revision1_blend_t60(f, fs, damping, extra_loss=lambda f, fs: 0.0):
    t8 = DECAY * target(8000, damping); t16 = DECAY * target(16000, damping)
    rates = []
    for ms in rsm.LINE_MS:
        d = round(ms * rsm.size_scale(SIZE) * fs / 1000)
        g = 10 ** (-3 * d / (fs * DECAY))
        m8 = 10 ** (-3 * d / (fs * t8)) / g * 10 ** (extra_loss(8000, fs) / 20)
        m16 = 10 ** (-3 * d / (fs * t16)) / g * 10 ** (extra_loss(16000, fs) / 20)
        c, b = blend_fit(min(m8, 1.0), min(m16, 1.0), 2 * math.pi * 8000 / fs, 2 * math.pi * min(16000, 0.45 * fs) / fs)
        w = 2 * math.pi * f / fs
        mag = g * blend_mag(c, w) * mag1(b, w)
        rates.append((-20 * math.log10(mag) + extra_loss(f, fs)) / (d / fs))
    return 60.0 / (sum(rates) / len(rates)) / DECAY

def part1_2():
    print("Part 1. The target: today's 48 kHz Normal, Mod 25 %. T60 / Decay at 4, 8, 12, 16 kHz")
    for dmp in (0.0, 0.25, 0.45, 0.70, 1.0):
        print(f"  Damping {dmp * 100:3.0f} %: " + " ".join(f"{target(f, dmp):5.2f}" for f in FREQS))
    print("\n  For contrast, today at Mod 0 (whole-sample reads), Damping 45 %, by rate:")
    for fs in (44100, 48000, 96000, 192000):
        print(f"    {fs / 1000:5.1f} kHz: " + " ".join(f"{rsm.loop_t60(f, fs, DECAY, 0.45, SIZE) / DECAY:5.2f}" for f in FREQS))
    print("\nPart 2. Revision 1 (all-pass reads; one-pole fitted at 8 kHz), T60 / Decay, against the target")
    for dmp in (0.0, 0.45, 1.0):
        tg = [target(f, dmp) for f in FREQS]
        print(f"  Damping {dmp * 100:3.0f} %, target         " + " ".join(f"{v:5.2f}" for v in tg))
        for fs in (44100, 48000, 96000, 192000):
            r = [revision1_t60(f, fs, dmp) for f in FREQS]
            print(f"    Eco/Normal {fs / 1000:5.1f} kHz  " + " ".join(f"{v:5.2f}" for v in r))
        for fs in (48000, 96000):
            r = [revision1_t60(f, fs, dmp, rsm.lagrange_loss_db) for f in FREQS]
            print(f"    High       {fs / 1000:5.1f} kHz  " + " ".join(f"{v:5.2f}" for v in r))
    for label, fn in (("Two one-poles per line, fitted at 8 and 16 kHz (real poles can't make the top steep enough):", revision1_two_t60),
                      ("A two-tap blend and a one-pole per line, fitted at 8 and 16 kHz:", revision1_blend_t60)):
        print("\n  " + label)
        for dmp in (0.0, 0.45, 1.0):
            tg = [target(f, dmp) for f in FREQS]
            print(f"  Damping {dmp * 100:3.0f} %, target         " + " ".join(f"{v:5.2f}" for v in tg))
            for fs in (44100, 48000, 96000, 192000):
                r = [fn(f, fs, dmp) for f in FREQS]
                print(f"    Eco/Normal {fs / 1000:5.1f} kHz  " + " ".join(f"{v:5.2f}" for v in r))
            for fs in (48000, 96000):
                r = [fn(f, fs, dmp, rsm.lagrange_loss_db) for f in FREQS]
                print(f"    High       {fs / 1000:5.1f} kHz  " + " ".join(f"{v:5.2f}" for v in r))

# --- part 3 -----------------------------------------------------------------------------------------
FS = 48000.0

def exact(fsig, t):
    return np.sin(2 * math.pi * fsig * t)

def read_test(fsig, delay_of, n, mode, switch_at=None):
    """Read a sine through a line whose delay (samples) at sample i is delay_of(i)."""
    t = np.arange(n + 4000) / FS
    x = exact(fsig, t - 4000 / FS)   # x[j] is the sine at time (j - 4000) / FS
    y = np.empty(n); state = 0.0; prevM = None
    for i in range(n):
        D = delay_of(i)
        use_ap = mode == "allpass" or (mode == "switch" and i >= switch_at)
        j = i + 4000
        if not use_ap:
            M = int(math.floor(D)); fr = D - M
            a0 = x[j - M]; a1 = x[j - M - 1]
            y[i] = a0 + fr * (a1 - a0)
            state = y[i]; prevM = None
        else:
            M = int(math.floor(D - 0.5)); eta = D - M          # eta in [0.5, 1.5)
            a = (1 - eta) / (1 + eta)
            if prevM is not None and M != prevM:
                pass   # the state is kept across a change of M: that's the transient measured
            y[i] = a * x[j - M] + x[j - M - 1] - a * state
            state = y[i]; prevM = M
    ideal = np.array([exact(fsig, (i - delay_of(i)) / FS) for i in range(n)])
    return y, ideal

def err_db(y, ideal, skip=200):
    e = y[skip:] - ideal[skip:]
    return 10 * math.log10(np.mean(e * e) / np.mean(ideal[skip:] ** 2) + 1e-30), 20 * math.log10(np.max(np.abs(e)) + 1e-30)

def part3():
    print("\nPart 3. A moving read: error against an exact fractional delay, mean (dB against the signal) / worst sample (dBFS)")
    n = int(FS * 1.0)
    mod = lambda i: 2000 + 7.2 * math.sin(2 * math.pi * 1.28 * i / FS)
    size = lambda i: 2000 + 0.2 * i if i < 8000 else 2000 + 0.2 * 8000
    for fsig in (1000.0, 8000.0):
        for name, dl in (("Mod 25 %", mod), ("Size move, then still", size)):
            cells = []
            for mode in ("linear", "allpass"):
                y, ideal = read_test(fsig, dl, n, mode)
                m, w = err_db(y, ideal)
                cells.append(f"{mode} {m:6.1f} / {w:6.1f}")
            y, ideal = read_test(fsig, dl, n, "switch", switch_at=8000)
            m, w = err_db(y[7800:], ideal[7800:], skip=0)
            m2, w2 = err_db(y[9000:], ideal[9000:], skip=0)
            cells.append(f"linear to all-pass at the stop: around it {w:6.1f}, after {m2:6.1f}")
            print(f"  {int(fsig):5d} Hz, {name:22s}: " + " | ".join(cells))

if __name__ == "__main__":
    part1_2(); part3()
