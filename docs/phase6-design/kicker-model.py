# Soul Kicker design model (docs/phase6-design/kicker.md). Run: python kicker-model.py (a few minutes).
# Builds on round 2's line-by-line ports (docs/research/phase6/sound/kicker-sound-model.py), at 48 kHz.
# Part 1, S1: where a new hit is found. Round 2's variant C finds it by Sub length's rule (the envelope over
#   1.6x its 30 ms average), which fires 14-36 ms into the kick. Variant E finds it on the detector band's own
#   rise (a 0.5 ms / 10 ms follower over twice its 40 ms average) and restarts the sub's phase from the band's last
#   upward crossing, the kick's first, after the fact; the pitch starts at Cutoff's (half of it at -1 oct) and is
#   measured from the next two crossings, not from that one, whose cycle the detector's low-pass stretches. A start
#   from silence does the same. Against the ideal sub: energy over the first 10/20/40/100
#   ms, polarity per hit, pitch error, the hit-to-hit spread; how late the onset is found; false onsets on a held
#   808 and on hi-hat bleed.
# Part 2, KICKER-1: the sub's envelope. The band's peak over a 25 ms window, then 1 ms / 30 ms (round 2), against
#   Plinth's 5 ms / 80 ms follower: distortion on a steady 55 Hz and a decaying 808, how well it follows the 808's
#   decay, its first 10 ms on a kick, and how long the sub lasts after the note.
# Part 3, S2: lookahead with E (the dry path delayed, the generator sees the kick early).
# Part 4, S5: Boost length. The added band faded after Length (20 ms raised cosine), back in over 2 ms at the next
#   onset (E's rule on the input below 150 Hz): the low end's first 100 ms and its tail, and what the fade-in adds
#   above 1 kHz.
import math, os, importlib.util
import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location(
    "k2", os.path.join(HERE, "..", "research", "phase6", "sound", "kicker-sound-model.py"))
k2 = importlib.util.module_from_spec(spec); spec.loader.exec_module(k2)
FS, SubGen, kick_ref, kick_ideal, note808 = k2.FS, k2.SubGen, k2.kick_ref, k2.kick_ideal, k2.note808
db, rms_db, window_energy, lp4, hp15, Svf, SvfC, Hp15 = (k2.db, k2.rms_db, k2.window_energy, k2.lp4, k2.hp15,
                                                       k2.Svf, k2.SvfC, k2.Hp15)


class Onset:
    """E's rule: a 0.5 ms / 10 ms peak follower of |s| over twice its own 40 ms average, at least 40 ms apart."""
    def __init__(self, floor):
        self.a = 1 - math.exp(-1 / (0.0005 * FS)); self.r = 1 - math.exp(-1 / (0.010 * FS))
        self.s = 1 - math.exp(-1 / (0.040 * FS))
        self.fast = 0.0; self.slow = 0.0; self.since = 10 ** 9; self.floor = floor

    def tick(self, v):
        m = abs(v)
        self.fast += (self.a if m > self.fast else self.r) * (m - self.fast)
        self.since += 1
        hit = self.fast > 2.0 * self.slow and self.fast > self.floor and self.since > int(0.04 * FS)
        if hit:
            self.since = 0
        self.slow += (self.fast - self.slow) * self.s
        return hit


class SubGenE(SubGen):
    """Variant E: the hit found on the band's rise; the sub restarted from the band's last upward crossing."""
    def __init__(self, **kw):
        kw.setdefault("arm_at_start", True)
        super().__init__(**kw)
        self.onset = Onset(self.sens); self.last_up = -1.0; self.pv = 0.0; self.found = []

    def process(self, x):
        self.now += 1
        band = self.dc.tick(self.hp20, x)[2]
        band = self.det[0].tick(self.dcoef[0], band)[0]
        band = self.det[1].tick(self.dcoef[1], band)[0]
        if self.pv <= 0 < band:
            self.last_up = self.now - 1 + (-self.pv) / (band - self.pv)
        self.pv = band
        if self.onset.tick(band):
            self.found.append(self.now)
            if self.running and self.last_up > 0 and self.now - self.last_up < FS / (0.8 * self.cut):
                # forget the old pitch; the last upward crossing is the new hit's first
                self.old_phase, self.old_inc, self.xfade = self.phase, self.inc, 1.0
                self.lastP = self.prevP = -1.0; self.last = -1.0      # it anchors the phase, not the period
                use = FS / self.cut; self.inc = 1 / (self.div * use)
                self.cross = 0; self.corr_left = 0
                self.phase = ((self.now - self.last_up + self.gd(FS / use)) * self.inc) % 1.0
                self.armed = False; self.cand = -1.0
        m = abs(band)
        if self.window:
            self.hist.append(m)
            if len(self.hist) > self.window:
                self.hist.pop(0)
            m = max(self.hist)
        if m > self.env:
            self.env += self.att * (m - self.env)
        else:
            self.env += self.rel * (m - self.env)
        was = self.running
        self.track(band)
        if self.running and not was:                              # a start from silence: the same start pitch
            self.inc = 1 / (self.div * FS / self.cut); self.last = -1.0
        open_ = self.env > self.sens
        self.gate = min(max(self.gate + (self.gate_step if (open_ and self.running) else -self.gate_step), 0.0), 1.0)
        if not open_ and self.gate <= 0:
            self.running = False; self.armed = True
        s = 0.0
        if self.running:
            step = self.inc
            if self.corr_left > 0:
                step += self.corr; self.corr_left -= 1
            self.phase = (self.phase + step) % 1.0
            s = math.sin(2 * math.pi * self.phase) * self.env * self.gate
            if self.xfade > 0:
                self.old_phase = (self.old_phase + self.old_inc) % 1.0
                w = self.xfade; self.xfade = max(0.0, self.xfade - 1 / (0.002 * FS))
                s = s * (1 - w) + math.sin(2 * math.pi * self.old_phase) * self.env * self.gate * w
        self.raw.append(s); self.incs.append(self.inc)
        s = self.out[0].tick(self.ocoef[0], s)[0]
        s = self.out[1].tick(self.ocoef[1], s)[0]
        return self.sub.process(s)


def run(cls, x, **kw):
    g = cls(**kw)
    return np.array([g.process(v) for v in x]), g


def hit_figures(y, g, x, ideal, period, hits):
    rows, signs = [], ""
    for h in range(1, hits):
        seg = slice(int(h * period * FS), int((h + 1) * period * FS))
        a, b = y[seg], ideal[seg]
        rows.append([window_energy(a, b, ms) for ms in (10, 20, 40, 100)])
        c = np.dot(a[:2880], b[:2880]) / math.sqrt(np.dot(a[:2880], a[:2880]) * np.dot(b[:2880], b[:2880]) + 1e-30)
        signs += "+" if c > 0.3 else ("-" if c < -0.3 else "0")
    r = np.median(np.array(rows), axis=0)
    hz = np.array(g.incs) * FS; errs = []
    for h in range(1, hits):
        for ms in range(5, 41):
            i = int((h * period + ms * 0.001) * FS)
            errs.append(1200 * math.log2(max(hz[i], 1.0) / ((50 + 70 * math.exp(-ms / 30)) / 2)))
    errs = np.abs(errs)
    mix = x + y * 10 ** (-9 / 20)
    lv = [rms_db(mix[int(h * period * FS): int((h * period + 0.06) * FS)]) for h in range(1, hits)]
    return (f"{r[0]:+6.1f} {r[1]:+6.1f} {r[2]:+6.1f} {r[3]:+6.1f} dB; hits {signs}; pitch error median "
            f"{np.median(errs):4.0f}, worst {errs.max():5.0f} cents; spread {max(lv) - min(lv):4.2f} dB")


VARIANTS = [("today", SubGen, {}),
            ("C: Sub length's rule (round 2)", SubGen, {"arm_at_start": True, "retrigger": True, "fresh": True, "half": False}),
            ("E: the band's rise, phase from its crossing", SubGenE, {"fresh": True, "half": False})]


def part1():
    print("Part 1. S1: where a new hit is found (Cutoff 100, -1 oct, -40 dB, Sub low-pass 120)")
    print("   energy against the ideal over the first 10/20/40/100 ms; polarity per hit; pitch error 5-40 ms; spread of kick + sub")
    for period, hits, what in ((1.0, 3, "kicks 1 s apart"), (0.5, 8, "120 BPM"), (0.375, 8, "160 BPM"), (0.3, 8, "200 BPM")):
        x, ideal = kick_ideal(period, hits)
        print(f"   {what}:")
        for label, cls, kw in VARIANTS:
            y, g = run(cls, x, **kw)
            late = ""
            if cls is SubGenE:
                d = [(n - h * period * FS) / FS * 1000 for h in range(1, hits) for n in g.found
                     if 0 <= n - h * period * FS < 0.1 * FS]
                late = f"; found {min(d):.1f}-{max(d):.1f} ms after the hit, {len(g.found)} onsets for {hits} hits"
            print(f"     {label:<38}: {hit_figures(y, g, x, ideal, period, hits)}{late}")
    x, ph, amp = note808()
    ideal = hp15(lp4(amp * np.sin(ph / 2), 120.0))
    for label, cls, kw in (("A (round 2: armed at a reset)", SubGen, {"arm_at_start": True}), ("E", SubGenE, {"fresh": True, "half": False})):
        y, g = run(cls, x, **kw)
        start = np.argmax(np.abs(np.array(g.raw)) > 0) / FS * 1000
        print(f"   an 808 from silence, {label:<30}: sub starts {start:4.1f} ms; "
              + " ".join(f"{window_energy(y, ideal, ms):+6.1f}" for ms in (10, 20, 40, 100)) + " dB")
    x, _, _ = note808(seconds=2.0, decay=1.2)
    _, g = run(SubGenE, x, fresh=True, half=False)
    print(f"   a held 808 (2 s, 70 to 55 Hz): E finds {len(g.found)} onset(s) at "
          + ", ".join(f"{n / FS * 1000:.0f} ms" for n in g.found))
    rng = np.random.default_rng(5)
    x = kick_ref(8, 0.5); t = np.arange(len(x)) / FS
    hat = np.zeros(len(x))
    for k in range(32):                                       # 16ths of hi-hat bleed at -20 dBFS, 4 kHz-ish noise
        i = int(k * 0.125 * FS); n = int(0.03 * FS)
        hat[i:i + n] += 0.1 * rng.standard_normal(n) * np.exp(-np.arange(n) / (0.008 * FS))
    hat = hat - lp4(hat, 2000.0)
    _, g = run(SubGenE, x + hat, fresh=True, half=False)
    print(f"   the 120 BPM kicks with 16ths of hi-hat bleed at -20 dBFS: E finds {len(g.found)} onsets for 8 hits")
    print()


def part2():
    print("Part 2. KICKER-1: the sub's envelope")
    seg = slice(int(0.3 * k2.FS), int(1.1 * k2.FS))
    xs, _, _ = note808(decay=1e9); x, _, amp = note808(); x2, _, _ = note808(f0=45.0, f_start=55.0)
    kx, ideal = kick_ideal(1.0, 3)
    def plinth(g):
        g.att = 1 - math.exp(-1 / (0.005 * FS)); g.rel = 1 - math.exp(-1 / (0.080 * FS))
    cases = (("today (1 ms / 30 ms)", {}, None), ("peak over 25 ms, then 1 / 30 ms", {"window_ms": 25.0}, None),
             ("Plinth: 5 ms / 80 ms", {}, plinth), ("peak over 25 ms, then 1 / 80 ms", {"window_ms": 25.0}, "w80"))
    for label, kw, tweak in cases:
        outs = []
        for sig in (xs, x, x2, kx):
            g = SubGen(**kw)
            if tweak is plinth:
                plinth(g)
            elif tweak == "w80":
                g.rel = 1 - math.exp(-1 / (0.080 * FS))
            envs = []
            y = np.empty(len(sig))
            for i, v in enumerate(sig):
                y[i] = g.process(v); envs.append(g.env)
            outs.append((y, np.array(envs)))
        thd = [k2.thd_of(outs[i][0], f, seg) for i, f in ((0, 27.5), (1, 27.5), (2, 22.5))]
        env = outs[1][1]
        band_amp = amp * 1.0
        follow = 20 * np.log10(env[int(0.3 * FS):int(1.1 * FS)] / band_amp[int(0.3 * FS):int(1.1 * FS)])
        ky = outs[3][0]; first = window_energy(ky[int(FS):], ideal[int(FS):], 10)
        # after the 808 stops: an 808 cut at 0.6 s
        xc = x.copy(); xc[int(0.6 * FS):] = 0.0
        g = SubGen(**kw)
        if tweak is plinth:
            plinth(g)
        elif tweak == "w80":
            g.rel = 1 - math.exp(-1 / (0.080 * FS))
        yc = np.array([g.process(v) for v in xc])
        lvl = np.abs(yc[int(0.6 * FS):]); ref = np.abs(yc[int(0.5 * FS):int(0.6 * FS)]).max()
        tail = np.nonzero(lvl > ref * 10 ** (-40 / 20))[0]
        tail_ms = (tail[-1] / FS * 1000) if len(tail) else 0.0
        print(f"   {label:<34}: distortion steady {thd[0]:7.1f}, 808 at 55 Hz {thd[1]:6.1f}, at 45 Hz {thd[2]:6.1f} dB; "
              f"envelope against the 808's level {np.median(follow):+5.2f} dB (spread {np.ptp(follow):4.2f}); "
              f"kick's first 10 ms {first:+6.1f} dB; sub lasts {tail_ms:4.0f} ms after the note to -40 dB")
    print()


def part3():
    print("Part 3. S2: lookahead with E (energy against the ideal over the first 10/20/40 ms, median over the hits)")
    for period, hits, what in ((1.0, 3, "kicks 1 s apart"), (0.5, 8, "120 BPM")):
        x, ideal = kick_ideal(period, hits)
        for label, cls, kw in VARIANTS[::2]:
            y, _ = run(cls, x, **kw)
            for ms in (0, 5, 10, 20):
                L = int(ms * 0.001 * FS)
                z = np.concatenate([y[L:], np.zeros(L)])
                rows = []
                for h in range(1, hits):
                    seg = slice(int(h * period * FS), int((h + 1) * period * FS))
                    rows.append([window_energy(z[seg], ideal[seg], w) for w in (10, 20, 40)])
                r = np.median(np.array(rows), axis=0)
                print(f"   {what:<16} {label:<38} lookahead {ms:2d} ms: {r[0]:+6.1f} {r[1]:+6.1f} {r[2]:+6.1f} dB")
    print()


def boost_len(x, f, q, wet_db, length_ms, dry_db=0.0):
    c = SvfC(f, q); s = Svf(); h = Hp15(); w = 10 ** (wet_db / 20); d = 10 ** (dry_db / 20)
    det = [Svf(), Svf()]; dc = [SvfC(150.0, k2.Q4A), SvfC(150.0, k2.Q4B)]
    on = Onset(10 ** (-40 / 20)); count = 10 ** 9; fade = int(0.02 * FS); up = int(0.002 * FS); L = int(length_ms * 0.001 * FS)
    gain = 0.0; out = np.empty(len(x)); start_gain = 0.0
    for i, v in enumerate(x):
        b = det[1].tick(dc[1], det[0].tick(dc[0], v)[0])[0]
        if on.tick(b):
            count = 0; start_gain = gain
        if count < up:
            u = count / up; target = start_gain + (1 - start_gain) * (0.5 - 0.5 * math.cos(math.pi * u))
        elif count < L:
            target = 1.0
        elif count < L + fade:
            target = 0.5 + 0.5 * math.cos(math.pi * (count - L) / fade)
        else:
            target = 0.0
        gain = target; count += 1
        out[i] = v * d + h.process(s.tick(c, v)[1] * c.k) * w * gain
    return out


def part4():
    print("Part 4. S5: Boost length on the reference kick (0.5 s apart); the low end below 150 Hz against the input,")
    print("   first 100 ms and 150-450 ms after the hit; and what the fade-in adds above 1 kHz in the hit's first 10 ms")
    x = kick_ref(3, 0.5)
    seg = slice(int(1.15 * FS), int(1.45 * FS)); head = slice(int(1.0 * FS), int(1.1 * FS)); click = slice(int(1.0 * FS), int(1.01 * FS))
    lx = lp4(x, 150.0)
    hi = lambda s: s - lp4(s, 1000.0)
    for name, f, q, w, dd in (("default (50 Hz, Q 2, Wet -12)", 50, 2.0, -12, 0), ("Deep Sub (42 Hz, Q 3, Wet -6)", 42, 3.0, -6, 0),
                              ("Safe Boom (50 Hz, Q 2, Wet 0, Dry -3)", 50, 2.0, 0, -3)):
        ref_hi = None
        for length in (None, 60.0, 120.0):
            y = k2.boost(x, f, q, w, dd) if length is None else boost_len(x, f, q, w, length, dd)
            ly = lp4(y, 150.0)
            hh = rms_db(hi(y)[click])
            if ref_hi is None:
                ref_hi = hh
            lab = "Off" if length is None else f"{length:.0f} ms"
            print(f"   {name:<38} {lab:>6}: first 100 ms {rms_db(ly[head]) - rms_db(lx[head]):+5.1f} dB, "
                  f"tail {rms_db(ly[seg]) - rms_db(lx[seg]):+5.1f} dB, above 1 kHz {hh - ref_hi:+5.2f} dB against Off")
    print()


if __name__ == "__main__":
    part1(); part2(); part3(); part4()
