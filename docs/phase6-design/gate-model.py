# Soul Gate design model (docs/phase6-design/gate.md). Run: python gate-model.py
# Reuses round 2's model (docs/research/phase6/sound/gate-sound-model.py: the curve exactly as
# GateDsp::gainFor builds it, at 48 kHz) and adds the designs:
# Part 1, S1: open in linear gain, floor + (1 - floor) x shaped; the release stays in dB. Opening times,
#         the click on a 60 Hz tone, and a retrigger half-way through a release: the gain step with and
#         without the position mapping (the opening restarts where its gain equals the gain at that moment).
# Part 2, S2: Noise x the gate's normalised gain (g - floor) / (1 - floor), against the audio: when each
#         has fallen 20 dB, at Range -inf and -20 dB.
# Part 3, S3: -inf as the -80 dB curve less its floor: time to -40 dB against Range -79.
# Part 4, S5: the expander's soft knee: static gain around Threshold, Knee 0 and 10 dB, Ratio 2 and 4.
# Part 5, GATE-10: the release multiplier from a hit's peak against the typical hit (a running mean in dB
#         over hits, 1/8 a hit), 2^(amount x difference / 6 dB), clamped to 1/4 .. 4.
# Part 6, GATE-11: Butterworth detector filters of order 2, 4 and 8: rejection of a 100 Hz kick under a
#         400 Hz Highpass, and the power-complementary "outside" for De-bleed (P6-GATE-8).
# Part 7, GATE-14: the latency of each lookahead length.
import contextlib, importlib.util, io, math, os
import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location("gsm", os.path.join(HERE, "..", "research", "phase6", "sound", "gate-sound-model.py"))
gsm = importlib.util.module_from_spec(spec)
with contextlib.redirect_stdout(io.StringIO()):
    spec.loader.exec_module(gsm)
fs = gsm.fs
shaped = gsm.shaped


def floor_of(range_db, s3=True):
    if range_db > -80.0:
        return 10.0 ** (range_db / 20.0)
    return 0.0  # -inf: exact 0 at the end, in both today's curve (by the shut test) and S3's


def release_gain(s, range_db, s3=True):
    return gsm.gain_floor80(s, range_db) if s3 else gsm.gain_ours(s, range_db)


def open_gain(s, range_db):
    f = floor_of(range_db)
    return f + (1.0 - f) * s


def part1():
    print("Part 1. S1: open in linear gain (ms from the start of the attack to each level)")
    print("   Attack  curve              -40 dB  -20 dB   -6 dB   -1 dB")
    for att in (0.5, 2.0, 5.0):
        for name, curve in (("today, -inf", lambda s: gsm.gain_ours(s, -200.0)),
                            ("S1, -inf", lambda s: open_gain(s, -200.0)),
                            ("today, -40", lambda s: gsm.gain_ours(s, -40.0)),
                            ("S1, -40", lambda s: open_gain(s, -40.0))):
            t = gsm.times_to([-40, -20, -6, -1], curve, att, False)
            print(f"   {att:4.1f}    {name:16s} " + " ".join(f"{x:7.2f}" for x in t))
    print("\n   A 60 Hz tone opened at its peak: energy above 1 kHz in the 30 ms after, re the total")
    for att in (0.5, 2.0, 5.0):
        a = gsm.opening_click(lambda s: gsm.gain_ours(s, -200.0), att)
        b = gsm.opening_click(lambda s: open_gain(s, -200.0), att)
        print(f"   Attack {att:3.1f} ms: today {a:6.1f} dB, S1 {b:6.1f} dB")

    print("\n   Retrigger half-way through a 100 ms release (position 0.5), Attack 2 ms")
    for r in (-200.0, -40.0):
        name = "-inf" if r <= -80 else f"{r:.0f}"
        g_now = release_gain(shaped(0.5), r)
        jump_unmapped = 20 * math.log10(max(open_gain(shaped(0.5), r), 1e-12) / g_now)
        f = floor_of(r)
        s_new = (g_now - f) / (1.0 - f)
        p_new = math.acos(1.0 - 2.0 * s_new) / math.pi
        g_mapped = open_gain(shaped(p_new), r)
        jump_mapped = 20 * math.log10(g_mapped / g_now)
        print(f"   Range {name:>4}: gain {20*math.log10(g_now):6.1f} dB; S1 without the mapping jumps {jump_unmapped:+6.1f} dB,"
              f" with it {jump_mapped:+.2e} dB (restarts at position {p_new:.3f})")


def part2():
    print("\nPart 2. S2: Noise follows the gate's normalised gain (Release 100 ms): ms until each is 20 dB down")
    for r in (-200.0, -20.0):
        name = "-inf" if r <= -80 else f"{r:.0f}"
        f = floor_of(r)
        a20 = gsm.times_to([-20], lambda s: release_gain(s, r) / 1.0, 100.0, True)[0]
        today20 = gsm.times_to([-20], lambda s: s, 100.0, True)[0]
        s2 = gsm.times_to([-20], lambda s: (release_gain(s, r) - f) / (1.0 - f), 100.0, True)[0]
        print(f"   Range {name:>4}: audio {a20:5.1f} ms, Noise today {today20:5.1f} ms, Noise S2 {s2:5.1f} ms")
    print("   (At Range -20 the audio never falls 20 dB below its floor's share; Noise S2 reaches 0 when shut, as today.)")


def part3():
    print("\nPart 3. S3: Release 100 ms, time to -40 dB")
    a = gsm.times_to([-40], lambda s: gsm.gain_ours(s, -79.0), 100.0, True)[0]
    b = gsm.times_to([-40], lambda s: gsm.gain_ours(s, -200.0), 100.0, True)[0]
    c = gsm.times_to([-40], lambda s: gsm.gain_floor80(s, -200.0), 100.0, True)[0]
    print(f"   -79 dB {a:5.1f} ms; -inf today {b:5.1f} ms; -inf S3 {c:5.1f} ms (difference to -79: {c - a:+.1f} ms)")


def expander_db(x, ratio, knee):
    # x = level - Threshold (dB); returns the gain in dB (<= 0), before the Range clamp.
    s = ratio - 1.0
    if knee <= 0.0:
        return s * min(x, 0.0)
    if x <= -knee / 2:
        return s * x
    if x >= knee / 2:
        return 0.0
    return -s * (x - knee / 2) ** 2 / (2 * knee)


def part4():
    print("\nPart 4. S5: the expander's soft knee, gain (dB) at a level re Threshold")
    xs = (-10.0, -5.0, -2.5, 0.0, 2.5, 5.0)
    print("   Ratio Knee  " + " ".join(f"{x:+6.1f}" for x in xs))
    for ratio in (2.0, 4.0):
        for knee in (0.0, 10.0):
            print(f"   {ratio:3.0f}:1 {knee:4.0f}  " + " ".join(f"{expander_db(x, ratio, knee):6.2f}" for x in xs))
    # continuity of value and slope at the knee's edges
    for ratio, knee in ((2.0, 10.0), (4.0, 10.0)):
        e = 1e-6
        for edge in (-knee / 2, knee / 2):
            dv = expander_db(edge + e, ratio, knee) - expander_db(edge - e, ratio, knee)
            sl = ((expander_db(edge + 2 * e, ratio, knee) - expander_db(edge + e, ratio, knee))
                  - (expander_db(edge - e, ratio, knee) - expander_db(edge - 2 * e, ratio, knee))) / e
            assert abs(dv) < 1e-4 and abs(sl) < 1e-3, (ratio, knee, edge, dv, sl)
    print("   value and slope continuous at both edges of the knee (checked)")


def part5():
    print("\nPart 5. GATE-10: release multiplier = 2^(amount x (hit - typical) / 6 dB), clamped 1/4 .. 4")
    print("   amount   -12 dB  -6 dB   0 dB  +6 dB  +12 dB (hit re the typical hit)")
    for amount in (0.0, 0.5, 1.0):
        row = [min(4.0, max(0.25, 2.0 ** (amount * d / 6.0))) for d in (-12, -6, 0, 6, 12)]
        print(f"   {amount*100:5.0f} %  " + " ".join(f"{v:6.2f}" for v in row))
    # A tom part: hits at -6, -18, -6, -18 ... dBFS; the typical (one-pole over hits, 1/8) settles mid-way.
    typical = -6.0
    peaks = [-6.0, -18.0] * 12
    mults = []
    for p in peaks:
        mults.append(min(4.0, max(0.25, 2.0 ** (1.0 * (p - typical) / 6.0))))
        typical += (p - typical) / 8.0
    print(f"   Alternating hits 12 dB apart, amount 100 %, Release 100 ms: after 24 hits the loud ones release over "
          f"{100*mults[-2]:.0f} ms, the soft ones over {100*mults[-1]:.0f} ms (typical {typical:.1f} dB)")
    print(f"   The first soft hit after a run of loud ones: {100*mults[1]:.0f} ms")


def part6():
    print("\nPart 6. GATE-11: Butterworth detector filters; a 100 Hz kick under a 400 Hz Highpass")
    for order, name in ((2, "12"), (4, "24"), (8, "48")):
        w = 100.0 / 400.0
        hp = 1.0 / math.sqrt(1.0 + w ** (-2 * order))
        lp = 1.0 / math.sqrt(1.0 + w ** (2 * order))
        print(f"   {name} dB/oct: kick heard at {20*math.log10(hp):6.1f} dB; |HP|^2 + |LP|^2 = {hp*hp + lp*lp:.6f}"
              f" (the same-order Butterworth low-pass is the 'outside' De-bleed hears)")
    # cost: the number of second-order sections per filter and channel
    print("   Sections per filter and channel: 1, 2, 4 (plus as many for De-bleed's complementary low-pass)")


def part7():
    print("\nPart 7. GATE-14: latency with Lookahead on")
    for ms in (50.0, 10.0):
        print(f"   {ms:4.0f} ms: {round(ms * 1e-3 * 48000)} samples at 48 kHz, {round(ms * 1e-3 * 96000)} at 96 kHz")


if __name__ == "__main__":
    part1(); part2(); part3(); part4(); part5(); part6(); part7()
