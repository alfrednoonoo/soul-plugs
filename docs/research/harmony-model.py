"""Fancy Harmony: a model of the engine and of the design note's tests (docs/harmony.md).

numpy only (a model, not a plugin dependency). The C++ engine is a transcription of
this file: the same constants and order of operations. The model runs offline on whole
signals, but each stage only looks as far ahead as the reported latency allows (the
detector's window is centred on the sample it describes, and a grain reaches one
period past its mark), so the streaming C++ produces the same output delayed by the
latency. Run:

    python docs/research/harmony-model.py [detect shift scale midi latency breaths snap]
"""
import math
import sys

import numpy as np

FS = 48000
HOP_MS = 2.0
F_MAX = 1000.0
RANGES = {"low": 60.0, "mid": 80.0, "high": 150.0}
MEASURE_FLOOR = 40.0      # the tests' own detector, below every range
SEARCH_MARGIN = 1.05      # the lag search reaches 5 % past each end of the range
LEVEL_GATE_DB = -50.0
OCTAVE_GUARD_ST = 9.0
OCTAVE_GUARD_FRAMES = 3
CENTRE_MS = 200.0         # the centre: the mean sung pitch over the last 200 ms of the note
HYSTERESIS_ST = 0.20
XFADE_MS = 10.0
SNAP_MS = 50.0
MIDI_FADE_MS = 20.0

SCALES = {
    "major": [0, 2, 4, 5, 7, 9, 11],
    "natural minor": [0, 2, 3, 5, 7, 8, 10],
    "harmonic minor": [0, 2, 3, 5, 7, 8, 11],
    "melodic minor": [0, 2, 3, 5, 7, 9, 11],
    "dorian": [0, 2, 3, 5, 7, 9, 10],
    "mixolydian": [0, 2, 4, 5, 7, 9, 10],
    "major pentatonic": [0, 2, 4, 7, 9],
    "minor pentatonic": [0, 3, 5, 7, 10],
}


# ---------------------------------------------------------------- helpers

def hz_to_st(f):
    return 69.0 + 12.0 * np.log2(np.asarray(f, dtype=float) / 440.0)


def st_to_hz(s):
    return 440.0 * 2.0 ** ((np.asarray(s, dtype=float) - 69.0) / 12.0)


def db(x):
    return 20.0 * math.log10(max(x, 1e-12))


def rms(x):
    return float(np.sqrt(np.mean(np.square(x)))) if len(x) else 0.0


def latency_samples(fs, rng):
    """Two periods of the lowest note looked for, plus one hop."""
    t_max = fs / RANGES[rng]
    return int(round(2.0 * t_max + hop_samples(fs)))


def hop_samples(fs):
    return int(round(fs * HOP_MS / 1000.0))


def decimation(fs, quality):
    """Normal: the smallest whole factor that brings the rate to 24 kHz or below."""
    if quality == "high":
        return 1
    d = 1
    while fs / d > 24000.0:
        d += 1
    return d


def lowpass_fir(d):
    """Windowed-sinc anti-alias filter for decimating by d (cut-off 0.45 of the new Nyquist)."""
    taps = 32 * d + 1
    n = np.arange(taps) - (taps - 1) / 2.0
    fc = 0.45 / d
    h = 2.0 * fc * np.sinc(2.0 * fc * n) * np.blackman(taps)
    return h / np.sum(h)


# ---------------------------------------------------------------- test signals

FORMANTS = [(700.0, 110.0), (1200.0, 120.0), (2600.0, 160.0)]


def formant_gain(f, formants=FORMANTS):
    g = np.ones_like(f)
    for fc, bw in formants:
        g *= fc * fc / np.sqrt((fc * fc - f * f) ** 2 + (bw * f) ** 2)
    return g


def vowel(f0, fs=FS, formants=FORMANTS, top=8000.0):
    """A pulse-like source through three formant resonances, from a per-sample f0 track (Hz)."""
    f0 = np.asarray(f0, dtype=float)
    phase = 2.0 * np.pi * np.cumsum(f0) / fs
    out = np.zeros(len(f0))
    chunk = fs // 4
    for s in range(0, len(f0), chunk):
        ph = phase[s:s + chunk]
        f = f0[s:s + chunk]
        k_max = int(top / max(np.min(f), 30.0))
        acc = np.zeros(len(ph))
        for k in range(1, k_max + 1):
            fk = k * f
            a = formant_gain(fk, formants) / (1.0 + fk / 200.0)
            a[fk > top] = 0.0
            acc += a * np.sin(k * ph)
        out[s:s + chunk] = acc
    return 0.5 * out / np.max(np.abs(out))


def vib_track(st, seconds, fs=FS, cents=0.0, rate=5.5):
    t = np.arange(int(seconds * fs)) / fs
    return st_to_hz(st + cents / 100.0 * np.sin(2 * np.pi * rate * t))


# ---------------------------------------------------------------- detector

def nsdf(seg):
    n = len(seg)
    size = 1 << int(math.ceil(math.log2(2 * n)))
    spec = np.fft.rfft(seg, size)
    r = np.fft.irfft(spec * np.conj(spec), size)[:n]
    pre = np.concatenate(([0.0], np.cumsum(seg * seg)))
    tau = np.arange(n)
    m = pre[n - tau] + (pre[n] - pre[tau])
    out = np.zeros(n)
    ok = m > 1e-12
    out[ok] = 2.0 * r[ok] / m[ok]
    return out


def pick_peak(d, tau_min, tau_max):
    """McLeod: the first positive-lobe maximum above 0.9 x the highest one."""
    pos = d > 0
    # skip the lobe at lag 0: start after the first down-crossing
    start = np.argmax(~pos)
    if not (~pos).any():
        return None, 0.0
    peaks = []
    i = start
    n = min(len(d) - 1, int(tau_max) + 2)
    while i < n:
        while i < n and d[i] <= 0:
            i += 1
        j = i
        best = i
        while j < n and d[j] > 0:
            if d[j] > d[best]:
                best = j
            j += 1
        if i < n and tau_min <= best <= tau_max and 0 < best < len(d) - 1:
            peaks.append(best)
        i = j
    if not peaks:
        return None, 0.0
    top = max(d[p] for p in peaks)
    for p in peaks:
        if d[p] >= 0.9 * top:
            a, b, c = d[p - 1], d[p], d[p + 1]
            den = a - 2 * b + c
            shift = 0.5 * (a - c) / den if den != 0 else 0.0
            return p + shift, b - 0.25 * (a - c) * shift
    return None, 0.0


def clarity_threshold(sensitivity):
    s = sensitivity / 100.0
    return 0.95 - 0.30 * s if s <= 0.5 else 0.80 - 0.40 * (s - 0.5)


class Track:
    def __init__(self, fs, hop, p, voiced, clarity):
        self.fs, self.hop, self.p, self.voiced, self.clarity = fs, hop, p, voiced, clarity

    def per_sample(self, n):
        """Pitch (semitones) and voicing at every sample; hop h describes sample h * hop."""
        t = np.arange(n) / self.hop
        idx = np.clip(np.round(t).astype(int), 0, len(self.p) - 1)
        p = np.interp(t, np.arange(len(self.p)), self.p)
        return p, self.voiced[idx]


def detect(x, fs=FS, rng="mid", quality="normal", sensitivity=50.0):
    d = decimation(fs, quality)
    xd = np.convolve(x, lowpass_fir(d), mode="same")[::d] if d > 1 else np.asarray(x, float)
    fsd = fs / d
    t_max = fsd / (RANGES[rng] if rng in RANGES else MEASURE_FLOOR)
    w = int(math.ceil(2 * t_max))
    tau_min = fsd / (F_MAX * SEARCH_MARGIN)
    hop = hop_samples(fs)
    n_hops = len(x) // hop + 1
    thr = clarity_threshold(sensitivity)
    half = w // 2
    pad = np.concatenate((np.zeros(half), xd, np.zeros(half + 1)))

    raw_p = np.zeros(n_hops)
    raw_v = np.zeros(n_hops, bool)
    clar = np.zeros(n_hops)
    for h in range(n_hops):
        c = int(round(h * hop / d))
        seg = pad[c:c + w]
        if db(rms(seg)) < LEVEL_GATE_DB:
            continue
        lag, cl = pick_peak(nsdf(seg - np.mean(seg)), tau_min, t_max * SEARCH_MARGIN)
        if lag is None:
            continue
        clar[h] = cl
        raw_p[h] = float(hz_to_st(fsd / lag))
        raw_v[h] = cl >= thr

    # voicing: two frames in a row must agree before the state changes
    voiced = np.zeros(n_hops, bool)
    state = False
    for h in range(n_hops):
        if raw_v[h] != state and h > 0 and raw_v[h - 1] == raw_v[h]:
            state = raw_v[h]
        voiced[h] = state

    # octave guard and median of three
    acc = np.zeros(n_hops)
    last = None
    pending = []
    hist = []
    out = np.zeros(n_hops)
    for h in range(n_hops):
        if not voiced[h] or not raw_v[h]:
            if not voiced[h]:
                last, pending, hist = None, [], []
            out[h] = out[h - 1] if h and voiced[h] else 0.0
            continue
        p = raw_p[h]
        if last is not None and abs(p - last) > OCTAVE_GUARD_ST:
            pending = [q for q in pending if abs(q - p) < 1.0] + [p]
            if len(pending) < OCTAVE_GUARD_FRAMES:
                p = last
            else:
                pending = []
        else:
            pending = []
        last = p
        hist = (hist + [p])[-3:]
        out[h] = float(np.median(hist))
    # a frame voiced with no estimate yet takes the next estimate
    for h in range(n_hops - 2, -1, -1):
        if voiced[h] and out[h] == 0.0:
            out[h] = out[h + 1]
    return Track(fs, hop, out, voiced, clar)


# ---------------------------------------------------------------- pitch marks

def runs(mask):
    edges = np.diff(np.concatenate(([0], mask.astype(int), [0])))
    return list(zip(np.where(edges == 1)[0], np.where(edges == -1)[0]))


def pitch_marks(x, period, voiced):
    """One mark per period at the cycle's largest sample, of the sign chosen at the run's start."""
    marks = []
    n = len(x)
    for s, e in runs(voiced):
        t = period[s]
        seg = x[s:min(n, s + int(t) + 1)]
        if len(seg) < 2:
            continue
        sign = 1.0 if np.max(seg) >= -np.min(seg) else -1.0
        m = s + int(np.argmax(sign * seg))
        run = []
        while m < e:
            run.append(m)
            t = period[m]
            lo, hi = int(m + 0.75 * t), int(m + 1.25 * t) + 1
            if hi >= n:
                break
            m = lo + int(np.argmax(sign * x[lo:hi]))
        marks.append(np.array([refine(x, m, sign) for m in run]))
    return marks


def refine(x, m, sign):
    """A mark to a fraction of a sample: the vertex of the parabola through the peak."""
    if m <= 0 or m >= len(x) - 1:
        return float(m)
    a, b, c = sign * x[m - 1], sign * x[m], sign * x[m + 1]
    den = a - 2 * b + c
    return m + (0.5 * (a - c) / den if den < 0 else 0.0)


# ---------------------------------------------------------------- shifter

def psola(x, period, mark_runs, ratio, gfac, voiced_env):
    """Pitch-synchronous overlap-add. ratio and gfac are per-sample arrays; gfac resamples
    each grain in time (formant factor). Returns the voiced output only."""
    out = np.zeros(len(x))
    n = len(x)
    for marks in mark_runs:
        if len(marks) < 2:
            continue
        # each mark's period is its measured spacing (mean of its two neighbours'), so the
        # grains follow every cycle of the singer, not the detector's smoothed estimate
        gaps = np.diff(marks).astype(float)
        spacing = np.empty(len(marks))
        spacing[0], spacing[-1] = gaps[0], gaps[-1]
        spacing[1:-1] = 0.5 * (gaps[:-1] + gaps[1:])
        # synthesis position counted in input cycles: phi = j at mark j, linear between marks.
        # Each synthesis mark moves phi on by 1/ratio, so at ratio 1 it lands on every mark
        # and otherwise the spacing changes smoothly from cycle to cycle.
        cycles = np.arange(len(marks), dtype=float)
        phi = 0.0
        while phi <= cycles[-1]:
            ts = float(np.interp(phi, cycles, marks))
            i = int(ts)
            j = int(round(phi))
            a = marks[j]
            ta = spacing[j]
            g = gfac[i]
            lo_half = ta / g
            k = np.arange(int(math.ceil(ts - lo_half)), int(math.floor(ts + lo_half)) + 1)
            k = k[(k >= 0) & (k < n)]
            u = (k - ts) / lo_half
            src = a + (k - ts) * g
            ok = (src >= 0) & (src < n - 1)
            w = 0.5 * (1.0 + np.cos(np.pi * u))
            r = ratio[i]
            # overlap density: grains 2*ta/g long every ta/r: power-normalise to the input's
            gain = math.sqrt(g / r)
            out[k[ok]] += gain * w[ok] * np.interp(src[ok], np.arange(n), x)
            phi += 1.0 / r
    return out


def ramp_env(mask, fs, ms=XFADE_MS):
    """0..1 envelope following a boolean mask with linear ramps of ms."""
    step = 1000.0 / (ms * fs)
    env = np.zeros(len(mask))
    v = 0.0
    for i, m in enumerate(mask):
        v = min(1.0, v + step) if m else max(0.0, v - step)
        env[i] = v
    return env


def one_pole(values, coeff_per_step, start=None):
    out = np.zeros(len(values))
    y = values[0] if start is None else start
    for i, v in enumerate(values):
        y += coeff_per_step * (v - y)
        out[i] = y
    return out


def tc(ms, step_ms):
    return 1.0 - math.exp(-step_ms / ms) if ms > 0 else 1.0


# ---------------------------------------------------------------- note choice

def scale_notes(key, scale):
    pcs = SCALES[scale]
    return np.array([m for m in range(0, 128) if (m - key) % 12 in pcs], dtype=float)


class ScaleChooser:
    """The sung note: the scale note nearest the centre, changed only past halfway + 20 cents."""

    def __init__(self, key, scale):
        self.notes = scale_notes(key, scale)
        self.idx = None

    def nearest(self, c):
        return int(np.argmin(np.abs(self.notes - c)))

    def note(self, c):
        if self.idx is None:
            self.idx = self.nearest(c)
            return self.idx
        cur = self.notes[self.idx]
        if c > cur and self.idx + 1 < len(self.notes):
            mid = 0.5 * (cur + self.notes[self.idx + 1])
            if c > mid + HYSTERESIS_ST:
                self.idx = self.nearest(c)
        elif c < cur and self.idx > 0:
            mid = 0.5 * (cur + self.notes[self.idx - 1])
            if c < mid - HYSTERESIS_ST:
                self.idx = self.nearest(c)
        return self.idx

    def reset(self):
        self.idx = None


def midi_assign(held):
    """Held notes to (tenor, alto, soprano): lowest first, from the three highest."""
    h = sorted(held)
    if not h:
        return None
    if len(h) == 1:
        return h[0], h[0], h[0]
    if len(h) == 2:
        return h[0], h[1], h[1]
    top = h[-3:]
    return top[0], top[1], top[2]


def centre_track(track):
    """The centre of the sung pitch per hop: the mean over the last CENTRE_MS of the voiced run
    (shorter at its start). A 300 ms one-pole let 5 to 6 cents of a 30-cent vibrato through;
    this settles to under 3 cents once it has seen one vibrato cycle."""
    n = int(round(CENTRE_MS / HOP_MS))
    c = np.zeros(len(track.p))
    start = None
    total = 0.0
    for h in range(len(track.p)):
        if not track.voiced[h]:
            start, total = None, 0.0
            continue
        if start is None:
            start = h
        total += track.p[h]
        if h - start >= n:
            total -= track.p[h - n]
        c[h] = total / min(n, h - start + 1)
    return c


def voice_offsets(track, mode, settings, glide_ms=40.0, key=0, scale="major", midi=None):
    """Each voice's shift in semitones per hop. settings: steps (Scale), semis (Fixed),
    octave (MIDI). midi: per-hop list of held notes."""
    c = centre_track(track)
    chooser = ScaleChooser(key, scale)
    raw = np.zeros(len(track.p))
    active = np.ones(len(track.p))
    for h in range(len(track.p)):
        if not track.voiced[h]:
            chooser.reset()
            raw[h] = raw[h - 1] if h else 0.0
            continue
        if mode == "fixed":
            raw[h] = settings
        elif mode == "scale":
            i = chooser.note(c[h])
            raw[h] = chooser.notes[i + settings] - chooser.notes[i]
        else:
            notes = midi[h]
            if notes is None:
                active[h] = 0.0
                raw[h] = raw[h - 1] if h else 0.0
            else:
                raw[h] = notes + 12 * settings + (track.p[h] - c[h]) - track.p[h]
    # in MIDI mode the offset carries the vibrato already; glide smooths note changes
    off = one_pole(raw, tc(glide_ms, HOP_MS)) if glide_ms > 0 else raw
    return off, active


def snap_offset(track, key, scale):
    c = centre_track(track)
    notes = scale_notes(key, scale)
    raw = np.array([notes[np.argmin(np.abs(notes - ci))] - ci if v else 0.0
                    for ci, v in zip(c, track.voiced)])
    # the smoothing starts from each run's first correction, so a note is corrected at once
    out = np.zeros(len(raw))
    k = tc(SNAP_MS, HOP_MS)
    y = None
    for h, v in enumerate(track.voiced):
        if not v:
            y = None
            out[h] = out[h - 1] if h else 0.0
            continue
        y = raw[h] if y is None else y + k * (raw[h] - y)
        out[h] = y
    return out


# ---------------------------------------------------------------- the engine

def render_voice(x, track, offset_hops, formant=0.0, keep_formants=True, breaths=0.6,
                 level_db=0.0, active_hops=None, fs=FS):
    n = len(x)
    p, voiced = track.per_sample(n)
    period = fs / st_to_hz(p)
    hop = track.hop
    t = np.arange(n) / hop
    off = np.interp(t, np.arange(len(offset_hops)), offset_hops)
    ratio = 2.0 ** (off / 12.0)
    g = np.full(n, 2.0 ** (formant / 12.0))
    if not keep_formants:
        g = g * ratio
    marks = pitch_marks(x, period, voiced)
    env = ramp_env(voiced, fs)
    wet = psola(x, period, marks, ratio, g, env)
    b = 0.0 if breaths <= 0 else 10 ** ((-60.0 + 60.0 * breaths) / 20.0)
    y = env * wet + (1.0 - env) * b * x
    if active_hops is not None:
        act = np.interp(t, np.arange(len(active_hops)), active_hops)
        y *= ramp_env(act > 0.5, fs, MIDI_FADE_MS)
    return 10 ** (level_db / 20.0) * y


# ---------------------------------------------------------------- measurement

def cents_err(track, expected_st, s0, s1):
    hop = track.hop
    h0, h1 = int(s0 / hop), int(s1 / hop)
    v = track.voiced[h0:h1]
    if not v.any():
        return float("inf")
    return float(np.max(np.abs(track.p[h0:h1][v] - expected_st[h0:h1][v]))) * 100.0


def harmonic_levels(y, f0, fs, lo=150.0, hi=4000.0):
    """Each harmonic's level in dB (Hann-windowed FFT of the steady middle), and its frequency."""
    n = 1 << int(math.floor(math.log2(len(y) // 2)))
    seg = y[(len(y) - n) // 2:(len(y) + n) // 2] * np.hanning(n)
    mag = np.abs(np.fft.rfft(seg))
    bins = fs / n
    f, lv = [], []
    k = 1
    while k * f0 < hi:
        if k * f0 > lo:
            c = int(round(k * f0 / bins))
            lv.append(20 * np.log10(np.max(mag[c - 3:c + 4]) + 1e-12))
            f.append(k * f0)
        k += 1
    return np.array(f), np.array(lv)


def source_envelope(f):
    return 20 * np.log10(formant_gain(f) / (1.0 + f / 200.0))


def formant_scale(y, f0, fs):
    """The factor s by which the spectral envelope has moved: the s whose envelope E(f / s)
    best fits the output's harmonic levels (rms dB, overall level removed), and that rms."""
    f, lv = harmonic_levels(y, f0, fs)
    best = (None, 1e9)
    for s in np.exp(np.linspace(math.log(0.4), math.log(2.5), 2001)):
        d = lv - source_envelope(f / s)
        e = float(np.sqrt(np.mean((d - d.mean()) ** 2)))
        if e < best[1]:
            best = (float(s), e)
    return best


# ---------------------------------------------------------------- tests

def test_detect():
    print("1. detector")
    worst = 0.0
    for fs in (48000, 44100, 96000):
        for rng, freqs in (("mid", (80, 110, 150, 220, 330, 440, 660, 1000)), ("low", (60, 80))):
            for f in freqs:
                for kind in ("sine", "vowel"):
                    on = int(0.2 * fs)
                    tr = np.zeros(int(0.8 * fs))
                    tr[on:] = f
                    if kind == "sine":
                        ph = 2 * np.pi * np.cumsum(tr) / fs
                        x = 0.5 * np.sin(ph) * (tr > 0)
                    else:
                        x = vowel(np.where(tr > 0, tr, f), fs) * (tr > 0)
                    trk = detect(x, fs, rng)
                    w = 2 * fs / RANGES[rng]
                    exp = np.full(len(trk.p), float(hz_to_st(f)))
                    err = cents_err(trk, exp, on + w, len(x) - w)
                    first = np.argmax(trk.voiced) * trk.hop - on
                    worst = max(worst, err)
                    if err > 5 or first > w:
                        print(f"   FAIL {fs} {rng} {f} Hz {kind}: {err:.2f} cents, voiced after {1000*first/fs:.1f} ms")
    print(f"   steady pitch within {worst:.2f} cents two windows after onset (target 5)")

    rs = np.random.default_rng(7)
    secs = 60
    notes = rs.uniform(hz_to_st(100), hz_to_st(500), secs * 2)
    st = np.repeat(notes, FS // 2)
    st = one_pole_fast(st, tc(30.0, 1000.0 / FS))
    t = np.arange(len(st)) / FS
    st = st + 0.5 * np.sin(2 * np.pi * 5.5 * t)
    x = vowel(st_to_hz(st))
    trk = detect(x)
    truth = st[np.minimum(np.arange(len(trk.p)) * trk.hop, len(st) - 1)]
    v = trk.voiced
    diff = np.abs(trk.p[v] - truth[v])
    print(f"   60 s vowel, ±50 cents vibrato: {np.sum(diff > 6):d} octave errors in {v.sum()} voiced frames "
          f"({100*v.mean():.1f} % voiced), 99th percentile {100*np.percentile(diff, 99):.1f} cents")
    for name, sig in (("noise", 0.25 * rs.standard_normal(5 * FS)), ("silence", np.zeros(2 * FS))):
        print(f"   {name}: {detect(sig).voiced.sum()} voiced frames (target 0)")


def one_pole_fast(v, k):
    out = np.empty_like(v)
    y = v[0]
    for i in range(len(v)):
        y += k * (v[i] - y)
        out[i] = y
    return out


def steady_vowel(f0, secs=2.0, fs=FS):
    return vowel(np.full(int(secs * fs), float(f0)), fs)


def test_shift():
    print("2. shift and formants")
    for f0 in (110.0, 220.0):
        x = steady_vowel(f0)
        trk = detect(x)
        s_in, e_in = formant_scale(x, f0, FS)
        print(f"   {f0:.0f} Hz input: envelope scale {s_in:.3f} (fit {e_in:.1f} dB rms)")
        cases = [(s_, k_, 0.0) for s_ in (7, -12) for k_ in (True, False)] + [(0, True, 3.0), (7, True, 3.0)]
        for semis, keep, form in cases:
            off = np.full(len(trk.p), float(semis))
            y = render_voice(x, trk, off, formant=form, keep_formants=keep, breaths=0.0)
            ty = detect(y, rng="measure", quality="high")
            exp = np.full(len(ty.p), float(hz_to_st(f0)) + semis)
            err = cents_err(ty, exp, int(0.3 * FS), int(1.7 * FS))
            r = 2 ** (semis / 12)
            want = 2 ** (form / 12) * (1.0 if keep else r)
            sc, fit = formant_scale(y[int(0.2 * FS):int(1.8 * FS)], f0 * r, FS)
            lev = db(rms(y[FS // 2:-FS // 2]) / rms(x[FS // 2:-FS // 2]))
            print(f"   {f0:.0f} Hz {semis:+d} st keep={keep!s:5} Formant {form:+.0f}: pitch {err:.2f} cents; "
                  f"envelope moved x{sc:.3f}, want x{want:.3f} ({100*(sc/want-1):+.1f} %, target 8; fit {fit:.1f} dB); "
                  f"level {lev:+.1f} dB")


def test_scale():
    print("3. Scale mode")
    ch = ScaleChooser(0, "major")
    for sung, name, want in ((60, "C4", 64), (59, "B3", 62)):
        i = ch.note(sung)
        print(f"   {name} +2 steps -> {int(ch.notes[i + 2])} (want {want})")
        ch.reset()
    i = ch.note(61.0)
    print(f"   C#4 counts as {int(ch.notes[i])} (C4 60 or D4 62 by nearness)")
    ch.reset()
    ch.note(60.0)
    flips = 0
    for c in 60 + 0.4 * np.sin(np.linspace(0, 40 * np.pi, 2000)):
        if ch.notes[ch.note(c)] != 60:
            flips += 1
    print(f"   C4 with ±40 cents: {flips} note changes (target 0)")

    secs = 2.0
    st = 60 + 0.4 * np.sin(2 * np.pi * 5.5 * np.arange(int(secs * FS)) / FS)
    x = vowel(st_to_hz(st))
    trk = detect(x)
    off, _ = voice_offsets(trk, "scale", 2, key=0, scale="major")
    y = render_voice(x, trk, off, breaths=0.0)
    ty = detect(y, quality="high")
    tx = detect(x, quality="high")
    # the voice against the lead, both measured by the same detector, so its smoothing cancels
    err = cents_err(ty, tx.p + 4, int(0.4 * FS), int(1.6 * FS))
    hops = np.arange(len(ty.p)) * ty.hop
    truth = st[np.minimum(hops, len(st) - 1)]
    din = cents_err(tx, truth, int(0.4 * FS), int(1.6 * FS))
    print(f"   C4 ±40 cents vibrato, +2 steps: voice within {err:.2f} cents of the lead + 4 semitones "
          f"(target 3; the measuring detector itself is {din:.2f} cents from the true lead)")


def test_midi():
    print("4. MIDI mode")
    for held, want in (([57, 60, 64], (57, 60, 64)), ([60], (60, 60, 60)), ([55, 57, 60, 64], (57, 60, 64)),
                       ([57, 64], (57, 64, 64))):
        print(f"   held {held} -> tenor, alto, soprano {midi_assign(held)} (want {want})")
    x = steady_vowel(220.0, 1.5)
    trk = detect(x)
    n = len(trk.p)
    rel = int(1.0 * FS / trk.hop)
    held = [69 if h < rel else None for h in range(n)]
    off, act = voice_offsets(trk, "midi", 1, glide_ms=0, midi=held)
    y = render_voice(x, trk, off, breaths=0.0, active_hops=act)
    ty = detect(y[:rel * trk.hop], quality="high")
    exp = np.full(len(ty.p), 81.0)
    print(f"   A4 held, Octave +1: voice within {cents_err(ty, exp, int(0.3*FS), int(0.9*FS)):.2f} cents of A5")
    after = y[rel * trk.hop + int(0.025 * FS):]
    print(f"   released: {db(np.max(np.abs(after)) / np.max(np.abs(y))):.1f} dB after 25 ms (target -80)")


def test_latency():
    print("5. latency")
    for rng in RANGES:
        for fs in (44100, 48000, 96000):
            print(f"   {rng} at {fs}: {latency_samples(fs, rng)} samples = {1000*latency_samples(fs, rng)/fs:.2f} ms")
    x = steady_vowel(150.0)
    trk = detect(x)
    y = render_voice(x, trk, np.zeros(len(trk.p)), breaths=0.0)
    a, b = x[FS // 4:-FS // 4], y[FS // 4:-FS // 4]
    print(f"   Fixed 0, a 150 Hz vowel: voice against dry correlation {np.corrcoef(a, b)[0, 1]:.5f} (target 0.99), "
          f"level {db(rms(b)/rms(a)):+.2f} dB")


def test_breaths():
    print("6. Breaths")
    x = 0.25 * np.random.default_rng(3).standard_normal(2 * FS)
    trk = detect(x)
    for b in (0.0, 1.0):
        for lev in (0.0, -6.0):
            y = render_voice(x, trk, np.full(len(trk.p), 4.0), breaths=b, level_db=lev)
            print(f"   noise, Breaths {int(100*b)} %, Level {lev:+.0f}: voice {db(rms(y)):+.1f} dBFS "
                  f"against input {db(rms(x)):+.1f}")


def test_snap():
    print("7. Snap lead to scale")
    secs = 1.5
    for rate, cents in ((5.5, 0.0), (4.5, 30.0), (5.5, 30.0), (7.0, 30.0)):
        st = 61.7 + cents / 100 * np.sin(2 * np.pi * rate * np.arange(int(secs * FS)) / FS)
        x = vowel(st_to_hz(st))
        trk = detect(x)
        y = render_voice(x, trk, snap_offset(trk, 0, "major"), breaths=1.0)
        ty = detect(y, quality="high")
        truth = detect(x, quality="high").p + 0.3
        onset = np.argmax(trk.voiced) * trk.hop
        errs = [cents_err(ty, truth, onset + int(a * FS), len(x) - FS // 5) for a in (0.1, 0.3)]
        print(f"   D4 sung 30 cents flat, ±{cents:.0f} cents vibrato at {rate} Hz: within {errs[0]:.2f} cents of "
              f"D4 + its vibrato from 100 ms, {errs[1]:.2f} from 300 ms (targets: 5 from 100 ms without vibrato, "
              f"5 from 300 ms with it)")


TESTS = {"detect": test_detect, "shift": test_shift, "scale": test_scale, "midi": test_midi,
         "latency": test_latency, "breaths": test_breaths, "snap": test_snap}

if __name__ == "__main__":
    for name in sys.argv[1:] or TESTS:
        TESTS[name]()
