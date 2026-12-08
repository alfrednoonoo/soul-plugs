# Soul MultiComp design model (docs/phase6-design/multicomp.md). Run: python multicomp-model.py
# Reuses round 2's band path (docs/research/phase6/sound/multicomp-sound-model.py, `run`: MultiComp's RMS
# detector, knee, attack, release, Auto release and a hold).
# Part 1, S1: the hold per band, half the period of the band's lower crossover (band 1: 31 Hz), at the
#         default crossovers and at 8 bands; THD of a sine 12 dB over threshold with Auto release on and
#         off, with and without the hold, to decide whether plain release gets it too.
# Part 2, S6: Crest. The detector hears max(RMS level, peak level - Crest), the peak follower instant
#         up and 30 ms down. A drum-like signal (a 2 ms click on a steady tone, 4 a second) at 2:1, threshold
#         -24 dB, RMS size 30 ms (with today's 5 ms RMS already catches most of a click): the gain reduction on the clicks and on the tone between them, Crest off against 6, 12 dB.
# Part 3, S7: Adaptive. A band's threshold rises by Adaptive x the band below's overshoot (its detector
#         level over its own threshold), capped at 12 dB. A loud bass line (band 1 at 9 dB over) with a
#         steady band 2 at 6 dB over: band 2's gain reduction, Adaptive 0, 50 and 100 %.
import contextlib, importlib.util, io, math, os
import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location("msm", os.path.join(HERE, "..", "research", "phase6", "sound", "multicomp-sound-model.py"))
msm = importlib.util.module_from_spec(spec)
with contextlib.redirect_stdout(io.StringIO()):
    spec.loader.exec_module(msm)
fs = msm.fs

def hold_ms(lower_hz):
    return 1000.0 / (2.0 * lower_hz)

def part1():
    print("Part 1. S1: the hold per band (half the period of the lower crossover)")
    for name, edges in (("4 bands (defaults)", [31, 120, 1200, 6000]),
                        ("8 bands, as Learn spreads them", [31, 60, 120, 250, 500, 1000, 2500, 6000])):
        print(f"  {name}: " + ", ".join(f"band {i + 1} {hold_ms(e):.1f} ms" for i, e in enumerate(edges)))
    print("\n  THD (dB) of a sine 12 dB over threshold, 2:1, Attack 10 ms, Release 120 ms, RMS 5 ms")
    for band, f, lower in (("band 1", 40, 31), ("band 1", 80, 31), ("band 2", 150, 120), ("band 2", 250, 120)):
        t = np.arange(int(fs * 2)) / fs; x = 0.5 * np.sin(2 * np.pi * f * t)
        cells = []
        for auto in (True, False):
            for h in (0.0, hold_ms(lower)):
                cells.append(f"{'Auto' if auto else 'plain'}{' + hold' if h else '       '} {msm.thd(msm.run(x, thr=-21, hold=h, auto=auto), f):7.1f}")
        print(f"  {band} {f:4d} Hz | " + " | ".join(cells))

def follower_db(level_db, att_ms, rel_ms):
    a = msm.coef(att_ms) if att_ms > 0 else 1.0; r = msm.coef(rel_ms)
    y = np.empty_like(level_db); e = -200.0
    for i, v in enumerate(level_db):
        e += (a if v > e else r) * (v - e); y[i] = e
    return y

def part2():
    print("\nPart 2. S6: Crest. A 2 ms click 18 dB over a steady 200 Hz tone, 4 a second; 2:1, threshold -24 dB, knee 0, RMS size 30 ms, Attack 10 ms")
    t = np.arange(int(fs * 2)) / fs
    x = 0.05 * np.sin(2 * np.pi * 200 * t)                       # about -29 dB rms
    click = ((t % 0.25) < 0.002) * 0.4 * np.sign(np.sin(2 * np.pi * 3000 * t))
    x = x + click
    c = msm.coef(30.0); ms = 0.0; rms_db = np.empty_like(x)
    for i, s in enumerate(x):
        ms += c * (s * s - ms); rms_db[i] = 10 * math.log10(max(ms, 1e-30))
    peak_db = follower_db(20 * np.log10(np.abs(x) + 1e-12), 0.0, 30.0)
    for crest in (None, 6.0, 12.0):
        det = rms_db if crest is None else np.maximum(rms_db, peak_db - crest)
        over = np.maximum(det - (-24.0), 0.0) * 0.5
        gr = follower_db(over, 10.0, 120.0)
        on_click = np.max(gr[((t % 0.25) < 0.004) & (t > 0.5)])
        between = np.median(gr[((t % 0.25) > 0.15) & (t > 0.5)])
        print(f"  Crest {'off' if crest is None else f'{crest:.0f} dB':6s}: reduction on the clicks {on_click:5.1f} dB, on the tone between them {between:5.1f} dB")

def part3():
    print("\nPart 3. S7: Adaptive. Band 1 9 dB over its threshold; band 2 steady 6 dB over; 2:1")
    for adaptive in (0.0, 0.5, 1.0):
        rise = min(12.0, adaptive * 9.0)
        over2 = max(0.0, 6.0 - rise)
        print(f"  Adaptive {adaptive * 100:3.0f} %: band 2's threshold +{rise:4.1f} dB, its reduction {over2 * 0.5:4.1f} dB (with band 1 quiet: 3.0 dB)")

if __name__ == "__main__":
    part1(); part2(); part3()
