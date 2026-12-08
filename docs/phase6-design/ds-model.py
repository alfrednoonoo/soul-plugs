# Soul DS (and DS-Mini) design model (docs/phase6-design/ds.md). Run: python ds-model.py (about a minute).
# Reuses round 2's port of fancy::dsp::DeEsser (docs/research/phase6/sound/ds-sound-model.py) and its test voice
# (round 2's parts 1-5 give the detector gap, Release's reach, the onset with Lookahead and S2's shelf).
# Part 1, S1's offset: S1 (the band's mean square over 5 ms) reads far lower than today's held peak. A fixed
#   offset is added to S1's level so that the default Threshold (-28 dB relative) sits in the gap between the
#   vowels (90th percentile) and the "s" (10th percentile) on the test voice. At the defaults (Range -12):
#   the cut on the "s" and the vowels' 4-9 kHz loss, today against S1 with the offset. And the factory
#   presets' Thresholds, where they land.
# Part 2, S3: release by the sibilant's length. A voice whose bursts alternate a 15 ms "t" and a 100 ms "s";
#   S1, Threshold for a 6 dB cut on the "s"; Release 60 ms. Auto release: the follower's release is
#   Release x clamp(d / 80 ms, 0.25, 1), d = how long the target has been over 0 since the cut was last
#   under 0.5 dB (the event's length, gaps inside it not counted).
#   How long the cut stays over 1 dB after each kind of burst, without and with.
# Part 3, DS-7: the latency of the new Lookahead choices.
import contextlib, importlib.util, io, math, os
import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location("dsm", os.path.join(HERE, "..", "research", "phase6", "sound", "ds-sound-model.py"))
dsm = importlib.util.module_from_spec(spec)
_quiet = io.StringIO()
# The round-2 model runs its own parts on import; keep only its functions and test voice.
src = open(spec.origin, encoding="utf-8").read().split('detectors = [("as built')[0]
with contextlib.redirect_stdout(_quiet):
    exec(compile(src, spec.origin, "exec"), dsm.__dict__)
fs = dsm.fs
x, ends, period, blen = dsm.x, dsm.ends, dsm.period, dsm.blen
hf, full, seg_db = dsm.hf, dsm.full, dsm.seg_db
vowel_segs, burst_segs = dsm.vowel_segs, dsm.burst_segs


def part1():
    print("Part 1. S1's offset (test voice, relative levels)")
    lv0, lv1 = [], []
    dsm.de_ess(x, levels=lv0)
    dsm.de_ess(x, levels=lv1, detector="rms")
    out = {}
    for name, lv in (("today", np.array(lv0)), ("S1", np.array(lv1))):
        vs = np.concatenate([lv[a:b] for a, b in vowel_segs])
        bs = np.concatenate([lv[e - blen + int(0.01 * fs):e] for e in ends])
        out[name] = (np.percentile(vs, 90), np.percentile(bs, 10))
        print(f"   {name:5s}: vowels p90 {out[name][0]:6.1f} dB, 's' p10 {out[name][1]:6.1f} dB")
    mid = 0.5 * sum(out["S1"])
    offset = -28.0 - mid
    print(f"   S1's gap mid-point {mid:.1f} dB: an offset of {offset:+.1f} dB puts it at the default Threshold, -28")
    offset = round(offset)
    print(f"   rounded: {offset:+.0f} dB (provisional; set on your clips)")
    print("\n   At the defaults (Threshold -28, Range -12):")
    for name, kw in (("today", dict()), (f"S1, offset {offset:+.0f}", dict(detector="rms", threshold=-28.0 - offset))):
        y, r = dsm.de_ess(x, **kw)
        print(f"   {name:16s} 's' 4-9 kHz {seg_db(x, y, burst_segs, hf):6.2f} dB, vowels 4-9 kHz {seg_db(x, y, vowel_segs, hf):6.2f} dB,"
              f" vowels full band {seg_db(x, y, vowel_segs, full):6.2f} dB")
    print("\n   The factory presets' Thresholds with S1 and the offset (relative dB, S1's raw scale in brackets):")
    for name, thr in (("Default", -28.0), ("Strong vocal", -32.0), ("Gentle (if -24)", -24.0)):
        print(f"   {name:16s} {thr:6.1f} ({thr - offset:6.1f}): over the vowels' p90 by {out['S1'][0] + offset - thr:+5.1f} dB,"
              f" over the 's' p10 by {out['S1'][1] + offset - thr:+5.1f} dB")
    return offset


def voice_tsk(seconds=4.0, short_ms=15.0, long_ms=100.0):
    """The test voice with its bursts alternating a short and a long one, each ending a 0.5 s period."""
    n = int(seconds * fs)
    t = np.arange(n)
    period = int(0.5 * fs)
    xs = x[:n].copy()
    # x holds noise in the last 100 ms of each period; rebuild those spans as vowel, then re-insert bursts.
    vowel = x[int(0.05 * fs):int(0.05 * fs) + period - blen - int(0.05 * fs)]
    lengths = []
    for k in range(int(seconds / 0.5)):
        end = (k + 1) * period
        start = end - blen
        if end > n:
            break
        seg = np.resize(vowel, blen)
        xs[start:end] = seg
        L = int((short_ms if k % 2 else long_ms) * 1e-3 * fs)
        xs[end - L:end] = x[end - L:end]
        lengths.append((end, L))
    return xs, lengths


def follow(target, attack_ms, release_ms, auto):
    att, base = dsm.coef(attack_ms), release_ms
    env = 0.0; d = 0; red = np.empty_like(target)
    for i, tg in enumerate(target):
        if env < 0.5 and tg <= 0.0:
            d = 0                              # the last event is over
        if tg > 0.0:
            d += 1
        if tg > env:
            env += att * (tg - env)
        else:
            rel = base * (min(1.0, max(0.25, d / (0.08 * fs))) if auto else 1.0)
            env += dsm.coef(rel) * (tg - env)
        red[i] = env
    return red


def part2(offset):
    print("\nPart 2. S3: release by the sibilant's length (S1, Release 60 ms)")
    xs, lengths = voice_tsk()
    # Threshold that cuts the long bursts 6 dB on average, as round 2's part 3.
    thr = dsm.thr_for_cut(x[:int(2.5 * fs)], [(e - blen, e) for e in ends if e <= int(2.5 * fs)], dict(detector="rms"))
    lv = []
    dsm.de_ess(xs, threshold=thr, rng_db=-24.0, detector="rms", levels=lv)
    lv = np.array(lv)
    target = np.array([max(0.0, min(dsm.reduction_curve(v, thr), 24.0)) for v in lv])
    for auto in (False, True):
        red = follow(target, 0.5, 60.0, auto)
        cells = {}
        for end, L in lengths[1:]:
            if end + int(0.35 * fs) > len(red):
                continue
            a = red[end:end + int(0.35 * fs)]
            peak = red[end - L:end].max()
            ms = np.argmax(a < 1.0) / fs * 1e3 if np.any(a < 1.0) else float("nan")
            cells.setdefault(L, []).append((peak, ms))
        row = ", ".join(f"{L / fs * 1e3:.0f} ms burst: peak cut {np.mean([p for p, _ in v]):4.1f} dB, under 1 dB {np.mean([m for _, m in v]):5.1f} ms after"
                        for L, v in sorted(cells.items()))
        print(f"   {'Auto release' if auto else 'plain':12s} {row}")


def part3():
    print("\nPart 3. DS-7: latency at 48 kHz")
    for ms in (5, 10, 15):
        print(f"   {ms:2d} ms: {ms * 48} samples")


if __name__ == "__main__":
    off = part1(); part2(off); part3()
