# Soul Kicker sound model (Phase 6 round 2, docs/research/phase6/sound/kicker.md). numpy only.
# Line-by-line ports of SubGenerator (plugins/kicker/src/SubGenerator.h), the Boost path's SVF
# band-pass and 15 Hz high-pass (KickerDsp.h:218), Sub length's fade (KickerDsp.h:245-272),
# KickerDucker (KickerDucker.h) and Auto gain's measurement (KickerProcessor.cpp, measureGainDb),
# at 48 kHz.
# 1. The sub's onset on a kick and an 808: its pitch, polarity and level in the first 10-100 ms of each
#    hit against an ideal sub (half the source's own phase, at its own level), today and with variants
#    A-D, and with a lookahead.
# 2. The sub's envelope on a held 808 note (round 1's P6-KICKER-1, rechecked on a decaying note).
# 3. Sub length's fade: what it puts above the sub low-pass.
# 4. Auto gain: the RMS trim against BS.1770 loudness, per preset.
# 5. Boost's tail: how much longer the kick rings at each preset.
# 6. Duck: the splatter of the 1 ms attack on a bass, against the kick that masks it.
# 7. Boost at Freq: what the wet path's 15 Hz high-pass takes from the sum at low Freq.
# Run: python docs/research/phase6/sound/kicker-sound-model.py
import math

import numpy as np

FS = 48000.0
SQ2 = math.sqrt(2.0)
Q4A, Q4B = 0.54119610014619698, 1.3065629648763766


# ---------------------------------------------------------------- fancy-core ports
class SvfC:
    def __init__(self, f, q):
        g = math.tan(math.pi * f / FS)
        self.k = 1.0 / q
        self.a1 = 1.0 / (1.0 + g * (g + self.k))
        self.a2 = g * self.a1
        self.a3 = g * self.a2


class Svf:
    def __init__(self):
        self.ic1 = self.ic2 = 0.0

    def tick(self, c, x):
        v3 = x - self.ic2
        v1 = c.a1 * self.ic1 + c.a2 * v3
        v2 = self.ic2 + c.a2 * self.ic1 + c.a3 * v3
        self.ic1 = 2 * v1 - self.ic1
        self.ic2 = 2 * v2 - self.ic2
        return v2, v1, x - c.k * v1 - v2          # low, band, high


class Hp15:                                        # Biquad::setButterworthHighPass, TDF-II
    def __init__(self, f=15.0):
        w = 2 * math.pi * f / FS
        cw, al = math.cos(w), math.sin(w) * SQ2 * 0.5
        a0 = 1 + al
        self.b0 = (1 + cw) * 0.5 / a0; self.b1 = -(1 + cw) / a0; self.b2 = self.b0
        self.a1 = -2 * cw / a0; self.a2 = (1 - al) / a0
        self.z1 = self.z2 = 0.0

    def process(self, x):
        y = self.b0 * x + self.z1
        self.z1 = self.b1 * x - self.a1 * y + self.z2
        self.z2 = self.b2 * x - self.a2 * y
        return y


def biquad(x, b, a):
    y = np.zeros(len(x)); z1 = z2 = 0.0
    for i, v in enumerate(x):
        o = b[0] * v + z1
        z1 = b[1] * v - a[1] * o + z2
        z2 = b[2] * v - a[2] * o
        y[i] = o
    return y


def lp4(x, f):                                     # the generator's 4th-order output low-pass
    s1, s2, c1, c2 = Svf(), Svf(), SvfC(f, Q4A), SvfC(f, Q4B)
    y = np.empty(len(x))
    for i, v in enumerate(x):
        y[i] = s2.tick(c2, s1.tick(c1, v)[0])[0]
    return y


def hp15(x):
    h = Hp15(); return np.array([h.process(v) for v in x])


# ---------------------------------------------------------------- SubGenerator, line by line
class SubGen:
    def __init__(self, cutoff=100.0, divisions=2, sens_db=-40.0, lowpass=120.0,
                 hold_ms=0.0, arm_at_start=False, gate_ms=5.0, window_ms=0.0, retrigger=False, fresh=False, half=True):
        self.cut, self.div, self.sens, self.lp = cutoff, divisions, 10 ** (sens_db / 20), lowpass
        self.att = 1 - math.exp(-1 / (0.001 * FS)); self.rel = 1 - math.exp(-1 / (0.030 * FS))
        self.gate_step = 1 / (gate_ms * 0.001 * FS)
        self.hp20 = SvfC(20.0, SQ2 * 0.5); self.dc = Svf()
        self.dcoef = [SvfC(cutoff, Q4A), SvfC(cutoff, Q4B)]; self.det = [Svf(), Svf()]
        self.ocoef = [SvfC(lowpass, Q4A), SvfC(lowpass, Q4B)]; self.out = [Svf(), Svf()]
        self.sub = Hp15()
        self.hold_n, self.hold_left = int(hold_ms * 0.001 * FS), 0   # variant: peak hold
        self.arm_at_start = arm_at_start                             # variant: first crossing counts
        self.window = int(window_ms * 0.001 * FS); self.hist = []    # variant: the band's peak over a window
        self.retrigger = retrigger; self.slow = 0.0; self.since_onset = 10 ** 9; self.pending = False
        self.slow_c = 1 - math.exp(-1 / (0.03 * FS)); self.old_phase = None; self.xfade = 0.0
        self.onsets = []
        self.fresh = fresh; self.up_at = -1.0; self.down_armed = False; self.halved = False  # variant C
        self.dcand = -1.0; self.half_use = FS / (0.8 * cutoff); self.half = half
        self.env = 0.0; self.prev = 0.0; self.armed = arm_at_start; self.cand = -1.0
        self.last = -1.0; self.lastP = -1.0; self.prevP = -1.0; self.cross = 0
        self.phase = 0.0; self.inc = 0.0; self.corr = 0.0; self.corr_left = 0
        self.running = False; self.gate = 0.0; self.now = 0.0
        self.raw = []; self.incs = []                                # sine x envelope x gate, before filters

    def gd(self, hz):
        lpp = lambda r, q: math.atan2(r / q, 1 - r * r)
        r = hz / self.cut
        lag = lpp(r, Q4A) + lpp(r, Q4B)
        lead = math.pi - lpp(hz / 20.0, SQ2 * 0.5)
        return (lag - lead) / (2 * math.pi * hz) * FS

    def track(self, band):
        h = 0.1 * self.env
        if self.prev <= 0 and band > 0:
            self.cand = self.now - 1 + (-self.prev) / (band - self.prev)
        if self.fresh and self.prev >= 0 and band < 0:              # variant C: the downward crossing's time
            self.dcand = self.now - 1 + self.prev / (self.prev - band)
        self.prev = band
        if band < -h:
            self.armed = True
            if self.fresh and self.half and self.down_armed and not self.halved and self.running and self.lastP < 0:
                self.half_period(self.dcand)                         # variant C: a first period from half a cycle
        if not self.armed or band <= h or self.cand < 0 or self.env <= self.sens:
            return
        self.armed = False
        crossing = self.cand; self.cand = -1.0
        restart = (self.pending and self.running) or not self.running
        if self.fresh and restart:                                   # variant C: a new hit forgets the old pitch
            self.lastP = self.prevP = -1.0; self.last = -1.0
            self.up_at = crossing; self.halved = False; self.down_armed = True
        period = crossing - self.last if self.last >= 0 else -1.0
        self.last = crossing
        if FS / 400 <= period <= FS / 15:
            self.prevP = self.lastP; self.lastP = period
        use = self.lastP if self.lastP > 0 else (self.half_use if (self.fresh and self.halved) else FS / (0.8 * self.cut))
        if self.lastP > 0 and self.prevP > 0:
            use = self.lastP * min(max(self.lastP / self.prevP, 0.77), 1.3)
        self.inc = 1 / (self.div * use)
        since = self.now - crossing + self.gd(FS / use)
        if self.pending and self.running:                            # variant B: restart at a new hit
            self.pending = False
            self.old_phase, self.old_inc, self.xfade = self.phase, self.inc, 1.0
            self.cross = 0; self.phase = (since * self.inc) % 1.0; self.corr_left = 0
            return
        self.pending = False
        if not self.running:
            self.running = True; self.cross = 0
            self.phase = (since * self.inc) % 1.0; self.corr_left = 0
            return
        self.cross = (self.cross + 1) % self.div
        target = (self.cross / self.div + since * self.inc) % 1.0
        err = target - self.phase; err -= round(err)
        self.corr_left = max(1, int(use)); self.corr = err / self.corr_left

    def half_period(self, down):
        """Variant C: half a cycle after the first upward crossing, the period is twice the time between them."""
        half = down - self.up_at
        self.halved = True
        if not (FS / 800 <= half <= FS / 30):
            return
        use = 2 * half
        self.half_use = use
        self.inc = 1 / (self.div * use)
        since = self.now - down + self.gd(FS / use)
        target = (0.5 / self.div + since * self.inc) % 1.0           # half a source cycle: a quarter of the sub's (-1 oct)
        err = target - self.phase; err -= round(err)
        self.corr_left = max(1, int(half)); self.corr = err / self.corr_left

    def process(self, x):
        self.now += 1
        band = self.dc.tick(self.hp20, x)[2]
        band = self.det[0].tick(self.dcoef[0], band)[0]
        band = self.det[1].tick(self.dcoef[1], band)[0]
        m = abs(band)
        if self.window:
            self.hist.append(m)
            if len(self.hist) > self.window:
                self.hist.pop(0)
            m = max(self.hist)
        if m > self.env:
            self.env += self.att * (m - self.env); self.hold_left = self.hold_n
        elif self.hold_left > 0:
            self.hold_left -= 1
        else:
            self.env += self.rel * (m - self.env)
        if self.retrigger:
            self.since_onset += 1
            if self.env > 1.6 * self.slow and self.since_onset > int(0.02 * FS) and self.env > self.sens:
                self.since_onset = 0; self.pending = True; self.armed = True; self.onsets.append(self.now)
            self.slow += (self.env - self.slow) * self.slow_c
        self.track(band)
        open_ = self.env > self.sens
        self.gate = min(max(self.gate + (self.gate_step if (open_ and self.running) else -self.gate_step), 0.0), 1.0)
        if not open_ and self.gate <= 0:
            self.running = False
            if self.arm_at_start:
                self.armed = True
        s = 0.0
        if self.running:
            step = self.inc
            if self.corr_left > 0:
                step += self.corr; self.corr_left -= 1
            self.phase = (self.phase + step) % 1.0
            s = math.sin(2 * math.pi * self.phase) * self.env * self.gate
            if self.xfade > 0:                                       # the old phase fades out over 2 ms
                self.old_phase = (self.old_phase + self.old_inc) % 1.0
                w = self.xfade; self.xfade = max(0.0, self.xfade - 1 / (0.002 * FS))
                s = s * (1 - w) + math.sin(2 * math.pi * self.old_phase) * self.env * self.gate * w
        self.raw.append(s); self.incs.append(self.inc)
        s = self.out[0].tick(self.ocoef[0], s)[0]
        s = self.out[1].tick(self.ocoef[1], s)[0]
        return self.sub.process(s)


def run_gen(x, **kw):
    g = SubGen(**kw)
    return np.array([g.process(v) for v in x]), g


# ---------------------------------------------------------------- signals
def kick_ref(n_hits=4, period=0.5):
    """Auto gain's reference kick (KickerProcessor.cpp measureGainDb): 50 + 70 e^(-t/30 ms) Hz,
    0.5 e^(-t/150 ms), restarting at phase 0 every 0.5 s."""
    n = int(n_hits * period * FS); x = np.empty(n); ph = 0.0
    for i in range(n):
        t = (i / FS) % period
        if t < 1 / FS:
            ph = 0.0
        ph += 2 * math.pi * (50 + 70 * math.exp(-t / 0.03)) / FS
        x[i] = 0.5 * math.exp(-t / 0.15) * math.sin(ph)
    return x


def source_phase_kick(period=0.5, n=None):
    """The reference kick's own phase, for the ideal sub (half of it)."""
    ph = np.empty(n); p = 0.0
    for i in range(n):
        t = (i / FS) % period
        if t < 1 / FS:
            p = 0.0
        p += 2 * math.pi * (50 + 70 * math.exp(-t / 0.03)) / FS
        ph[i] = p
    return ph


def note808(f0=55.0, f_start=70.0, glide=0.04, decay=0.8, seconds=1.2, amp=0.5):
    n = int(seconds * FS); t = np.arange(n) / FS
    f = f0 + (f_start - f0) * np.exp(-t / glide)
    ph = 2 * np.pi * np.cumsum(f) / FS
    return amp * np.exp(-t / decay) * np.sin(ph), ph, amp * np.exp(-t / decay)


def db(x):
    return 10 * math.log10(max(float(x), 1e-30))


def rms_db(x):
    return db(np.mean(np.asarray(x) ** 2))


# ---------------------------------------------------------------- 1. the sub's onset
def window_energy(a, b, ms):
    k = int(ms * 0.001 * FS)
    return db(np.sum(a[:k] ** 2) / np.sum(b[:k] ** 2))


def kick_ideal(period, hits):
    x = kick_ref(hits, period)
    ph = source_phase_kick(period, len(x))
    t = (np.arange(len(x)) / FS) % period
    return x, hp15(lp4(0.5 * np.exp(-t / 0.15) * np.sin(ph / 2), 120.0))


VARIANTS = [("today", {}),
            ("A: first crossing counts", {"arm_at_start": True}),
            ("B: a restart at each hit", {"arm_at_start": True, "retrigger": True}),
            ("C: B, and the old pitch forgotten", {"arm_at_start": True, "retrigger": True, "fresh": True, "half": False}),
            ("D: C, and a first pitch from half a cycle", {"arm_at_start": True, "retrigger": True, "fresh": True})]


def onset_report():
    print("1. The sub's onset against an ideal sub: half the source's own phase from the hit, at the band's")
    print("   level, through the same Sub low-pass and 15 Hz high-pass. Defaults: Cutoff 100, -1 oct, -40 dB, 120 Hz.")
    print("   Energy against the ideal over the first 10/20/40/100 ms of each hit (dB), and the sign of the")
    print("   correlation over the first 60 ms (+: the sub's first half-cycle goes with the kick's first one).")
    for period, hits, what in ((1.0, 3, "kicks 1 s apart (the gate closes between)"),
                               (0.5, 8, "kicks 0.5 s apart (120 BPM; the sub still runs at -35 dB)"),
                               (0.375, 8, "kicks 0.375 s apart (160 BPM)")):
        x, ideal = kick_ideal(period, hits)
        print(f"   {what}:")
        for label, kw in VARIANTS:
            y, g = run_gen(x, **kw)
            rows, signs = [], ""
            for h in range(1, hits):
                seg = slice(int(h * period * FS), int((h + 1) * period * FS))
                a, b = y[seg], ideal[seg]
                rows.append([window_energy(a, b, ms) for ms in (10, 20, 40, 100)])
                c = np.dot(a[:2880], b[:2880]) / math.sqrt(np.dot(a[:2880], a[:2880]) * np.dot(b[:2880], b[:2880]) + 1e-30)
                signs += "+" if c > 0.3 else ("-" if c < -0.3 else "0")
            r = np.median(np.array(rows), axis=0)
            hz = np.array(g.incs) * FS
            errs = []
            for h in range(1, hits):
                for ms in range(5, 41):
                    i = int((h * period + ms * 0.001) * FS)
                    errs.append(1200 * math.log2(max(hz[i], 1.0) / ((50 + 70 * math.exp(-ms / 30)) / 2)))
            errs = np.abs(errs)
            mix = x + y * 10 ** (-9 / 20)                          # Sub at its default, -9 dB
            lv = [rms_db(mix[int(h * period * FS): int((h * period + 0.06) * FS)]) for h in range(1, hits)]
            print(f"     {label:<36}: {r[0]:+6.1f} {r[1]:+6.1f} {r[2]:+6.1f} {r[3]:+6.1f} dB; hits {signs}; "
                  f"pitch error 5-40 ms median {np.median(errs):4.0f} cents, worst {errs.max():5.0f}; "
                  f"kick + sub level, first 60 ms, spread {max(lv) - min(lv):4.2f} dB")

    x, ph, amp = note808()
    ideal = hp15(lp4(amp * np.sin(ph / 2), 120.0))
    print("   an 808 note (70 to 55 Hz in 40 ms, decay 0.8 s), from silence:")
    for label, kw in VARIANTS[:2] + [("A, with a 1 ms gate", {"arm_at_start": True, "gate_ms": 1.0})]:
        y, g = run_gen(x, **kw)
        start = np.argmax(np.abs(np.array(g.raw)) > 0) / FS * 1000
        r = [window_energy(y, ideal, ms) for ms in (10, 20, 40, 100)]
        print(f"     {label:<42}: sub starts {start:4.1f} ms; {r[0]:+6.1f} {r[1]:+6.1f} {r[2]:+6.1f} {r[3]:+6.1f} dB")

    x, ideal = kick_ideal(1.0, 3)
    y, _ = run_gen(x)
    print("   a lookahead instead (the dry path delayed; the generator sees the kick early), kicks 1 s apart:")
    for ms in (5, 10, 20):
        L = int(ms * 0.001 * FS)
        z = np.concatenate([y[L:], np.zeros(L)])
        seg = slice(int(FS), int(2 * FS))
        r = [window_energy(z[seg], ideal[seg], w) for w in (10, 20, 40, 100)]
        print(f"     lookahead {ms:2d} ms{'':<21}: {r[0]:+6.1f} {r[1]:+6.1f} {r[2]:+6.1f} {r[3]:+6.1f} dB")
    print()


# ---------------------------------------------------------------- 2. the envelope on a decaying 808
def thd_of(y, f, seg):
    s = y[seg] * np.hanning(len(y[seg]))
    spec = np.abs(np.fft.rfft(s)) ** 2
    hz = np.fft.rfftfreq(len(s), 1 / FS)
    fund = spec[(hz > f * 0.8) & (hz < f * 1.2)].sum()
    rest = spec[(hz > f * 1.5) & (hz < 400)].sum()
    return db(rest / fund)


def envelope_report():
    print("2. The sub's envelope on an 808 note held 1.2 s (55 Hz, glide from 70 Hz over 40 ms, decay 0.8 s):")
    x, _, _ = note808()
    seg = slice(int(0.3 * FS), int(1.1 * FS))
    x2, _, _ = note808(f0=45.0, f_start=55.0)
    xs, _, _ = note808(decay=1e9)                            # a steady 55 Hz, round 1's case
    for label, kw in (("today (1 ms / 30 ms)", {}),
                      ("hold 25 ms on a rise (round 1's sketch)", {"hold_ms": 25.0}),
                      ("the band's peak over 25 ms", {"window_ms": 25.0})):
        r = [thd_of(run_gen(sig, **kw)[0], f, seg) for sig, f in ((xs, 27.5), (x, 27.5), (x2, 22.5))]
        print(f"   {label:<40}: sub distortion, steady 55 Hz {r[0]:7.1f}, 808 at 55 Hz {r[1]:6.1f}, 808 at 45 Hz {r[2]:6.1f} dB")
    print()


# ---------------------------------------------------------------- 3. Sub length's fade
def length_report():
    print("3. Sub length 150 ms on the 808: the fade's spectrum (20 ms, 60 dB in dB steps), against the sub's own")
    x, _, _ = note808()
    y, g = run_gen(x)
    n = len(y); L = int(0.15 * FS); F = int(0.02 * FS); k = np.arange(n)
    expo = np.ones(n); expo[k >= L] = 10 ** (-3 * (k[k >= L] - L) / F); expo[k >= L + F] = 0.0
    cos_ = np.ones(n); u = np.clip((k - L) / F, 0, 1); cos_ = 0.5 + 0.5 * np.cos(np.pi * u)
    raw = np.array(g.raw)
    win = slice(L - 1200, L + 2400)                            # 25 ms before the fade to 30 ms after its end
    hz = np.fft.rfftfreq(1 << 16, 1 / FS)
    ref = np.abs(np.fft.rfft(y[win] * np.hanning(3600), 1 << 16)) ** 2
    def above(sig, f):
        sp = np.abs(np.fft.rfft(sig[win] * np.hanning(3600), 1 << 16)) ** 2
        return db(sp[hz > f].sum() / ref[(hz > 15) & (hz < 60)].sum())
    cases = (("no fade (the sub going on)", y), ("today: exponential, after the filters", y * expo),
             ("raised cosine, after the filters", y * cos_), ("today's fade before the Sub low-pass", hp15(lp4(raw * expo, 120.0))))
    for label, sig in cases:
        print(f"   {label:<40}: above 100 Hz {above(sig, 100):6.1f}, above 200 Hz {above(sig, 200):6.1f}, above 500 Hz {above(sig, 500):6.1f} dB")
    print()


# ---------------------------------------------------------------- 4. Auto gain against loudness
K_PRE = ([1.53512485958697, -2.69169618940638, 1.19839281085285], [1.0, -1.69065929318241, 0.73248077421585])
K_RLB = ([1.0, -2.0, 1.0], [1.0, -1.99004745483398, 0.99007225036621])


def kweight(x):
    return biquad(biquad(x, *K_PRE), *K_RLB)


def boost(x, f, q, wet_db, dry_db=0.0):
    c = SvfC(f, q); s = Svf(); h = Hp15(); w = 10 ** (wet_db / 20); d = 10 ** (dry_db / 20)
    return np.array([v * d + h.process(s.tick(c, v)[1] * c.k) * w for v in x])


def with_sub(x, sub_db=-9.0, cutoff=100.0, lowpass=120.0, octave=2):
    y, _ = run_gen(x, cutoff=cutoff, lowpass=lowpass, divisions=octave)
    return x + y * 10 ** (sub_db / 20)


def autogain_report():
    print("4. Auto gain on its own reference kick (2 s, the last second measured, as measureGainDb):")
    print("   trim = the RMS change it removes; left = BS.1770 loudness after the trim, against the input")
    x = kick_ref(4, 0.5)
    half = slice(len(x) // 2, len(x))
    cases = [("Boost default (50 Hz, Q 2, Wet -12)", boost(x, 50, 2.0, -12)),
             ("Tight Kick (60 Hz, Q 1.5, Wet -9)", boost(x, 60, 1.5, -9)),
             ("Deep Sub (42 Hz, Q 3, Wet -6)", boost(x, 42, 3.0, -6)),
             ("Bass Lift (90 Hz, Q 1, Wet -12)", boost(x, 90, 1.0, -12)),
             ("Safe Boom (50 Hz, Wet 0, Dry -3)", boost(x, 50, 2.0, 0, -3)),
             ("Sub default (Sub -9 dB)", with_sub(x)),
             ("Sub: Deep 808 (Cutoff 90, Sub 0 dB)", with_sub(x, 0.0, 90.0)),
             ("Sub: Tom Drop (-2 oct, Cutoff 180, Sub -6)", with_sub(x, -6.0, 180.0, 120.0, 4))]
    kx = kweight(x)
    for label, y in cases:
        trim = rms_db(y[half]) - rms_db(x[half])
        loud = rms_db(kweight(y)[half]) - rms_db(kx[half])
        print(f"   {label:<44}: RMS +{trim:5.2f} dB, loudness +{loud:5.2f} LU; after the trim {loud - trim:+6.2f} LU")
    print()


# ---------------------------------------------------------------- 5. Boost's tail
def tail_report():
    print("5. Boost's tail on the reference kick: the low end (below 150 Hz) 150-450 ms after each hit, against the input")
    x = kick_ref(2, 0.5)
    seg = slice(int(0.65 * FS), int(0.95 * FS)); head = slice(int(0.5 * FS), int(0.6 * FS))
    lp = lambda s: lp4(s, 150.0)
    lx = lp(x)
    for label, f, q, w, d in (("default (50 Hz, Q 2, Wet -12)", 50, 2.0, -12, 0), ("Deep Sub (42 Hz, Q 3, Wet -6)", 42, 3.0, -6, 0),
                              ("Safe Boom (50 Hz, Q 2, Wet 0, Dry -3)", 50, 2.0, 0, -3), ("Q 10 at 50 Hz, Wet -6", 50, 10.0, -6, 0)):
        y = lp(boost(x, f, q, w, d))
        print(f"   {label:<40}: first 100 ms {rms_db(y[head]) - rms_db(lx[head]):+5.1f} dB, tail {rms_db(y[seg]) - rms_db(lx[seg]):+5.1f} dB")
    print()


# ---------------------------------------------------------------- 6. Duck's attack on a bass
def duck_gain(key, depth, release_ms, attack_ms=1.0):
    a = 1 - math.exp(-1 / (attack_ms * 0.001 * FS)); r = 1 - math.exp(-1 / (release_ms * 0.001 * FS))
    pr = 1 - math.exp(-1 / (0.03 * FS)); peak = env = 0.0; out = np.empty(len(key))
    for i, v in enumerate(np.abs(key)):
        peak = v if v > peak else peak + (v - peak) * pr
        want = depth * min(1.0, max(0.0, (20 * math.log10(max(peak, 1e-9)) + 24) / 12))
        env += (want - env) * (a if want > env else r)
        if want == 0 and env < 1e-4:
            env = 0.0
        out[i] = 10 ** (-env / 20)
    return out


def duck_report():
    print("6. Duck 6 dB on a held 55 Hz bass, keyed by a kick: what the duck's onset puts above 200 Hz")
    n = int(1.0 * FS); t = np.arange(n) / FS
    bass = 0.35 * np.sin(2 * np.pi * 55 * t)
    rng = np.random.default_rng(3)
    s0 = int(0.5 * FS); m = np.arange(int(0.3 * FS)); tm = m / FS
    kick = np.zeros(n)
    kick[s0:s0 + len(m)] = 0.8 * np.sin(2 * np.pi * 50 * tm) * np.exp(-tm / 0.12)
    click = np.zeros(n); click[s0:s0 + 144] = 0.3 * rng.standard_normal(144) * np.exp(-np.arange(144) / 72)
    win = slice(s0 - 240, s0 + 960)                          # 5 ms before to 20 ms after
    hz = np.fft.rfftfreq(1 << 15, 1 / FS)
    def hf(sig):
        return np.abs(np.fft.rfft(sig[win] * np.hanning(1200), 1 << 15)) ** 2
    ref = hf(bass)[(hz > 40) & (hz < 70)].sum()
    for label, att in (("1 ms (today)", 1.0), ("3 ms", 3.0), ("5 ms", 5.0)):
        g = duck_gain(kick + click, 6.0, 120.0, att)
        out = hf(bass * g)
        print(f"   attack {label:<12}: above 200 Hz {db(out[hz > 200].sum() / ref):6.1f} dB, above 1 kHz "
              f"{db(out[hz > 1000].sum() / ref):6.1f} dB of the bass")
    k_only = hf(kick + click)
    print(f"   the kick itself (body and a 3 ms click): above 200 Hz {db(k_only[hz > 200].sum() / ref):6.1f} dB, above 1 kHz "
          f"{db(k_only[hz > 1000].sum() / ref):6.1f} dB of the bass")
    body = hf(kick)
    print(f"   a kick with no click: above 200 Hz {db(body[hz > 200].sum() / ref):6.1f} dB, above 1 kHz {db(body[hz > 1000].sum() / ref):6.1f} dB")
    print()


# ---------------------------------------------------------------- 7. Boost's 15 Hz high-pass at low Freq
def subsonic_report():
    print("7. Boost at Freq: the sum against the in-phase sum (1 + Wet), with the wet path's 15 Hz high-pass (analog)")
    for wet_db in (-12.0, 0.0):
        g = 10 ** (wet_db / 20); parts = []
        for f in (20, 25, 30, 40, 50, 80):
            s_ = 1j * f
            hp = s_ ** 2 / (s_ ** 2 + SQ2 * 15 * s_ + 15 ** 2)
            parts.append(f"{f} Hz {20 * math.log10(abs(1 + g * hp)) - 20 * math.log10(1 + g):+5.2f}")
        print(f"   Wet {wet_db:+5.1f} dB: " + ", ".join(parts) + " dB")
    print()


if __name__ == "__main__":
    onset_report()
    envelope_report()
    length_report()
    autogain_report()
    tail_report()
    duck_report()
    subsonic_report()
