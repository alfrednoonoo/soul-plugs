"""Phase 6, P6-DELAY-1: Soul Delay's read position when Mod rate or Random moves, at revision 0
(the value jumps, as in v1.7.4) and revision 1 (it glides over 30 ms: Rate in log Hz, Random
linearly; each lands exactly on the value asked for).

A model of DelayDsp::processTap's modulation for one tap in ms mode, Smooth time on, Depth held,
wet only, no feedback: the left output is the input read p(n) = head + offset(n) samples back, with
offset = amplitude x (1 + (1 - Random) x sin + Random x walk), amplitude = (2^(Depth/1200) - 1) /
(2 pi Rate) x rate, and the sine a phasor rotated by 2 pi Rate / rate each sample (the walk is the
same LCG random walk as the code). The input is a 1 kHz sine at -6 dBFS, so the output is
0.5 sin(2 pi 1000 (n - p(n)) / rate) (Hermite's own error, about 1e-4 here, left out).

Printed, for the cases in tests/DelayP6Tests.cpp: the largest step from one output sample to the
next from 0.1 s on, against the tone's own largest step (0.0654).

Run: python docs/research/phase6/delay-model.py
"""
import math

RATE = 48000.0
TAP_MS = 20.0
CHANGE_AT = 14400
LENGTH = int(0.8 * RATE)
COEF = 1.0 - math.exp(-1.0 / (0.03 * RATE))   # parameterMs = 30


class Glide:
    def __init__(self, value):
        self.current = self.target = value

    def next(self):
        if self.current != self.target:
            previous = self.current
            self.current += (self.target - self.current) * COEF
            if self.current == previous or abs(self.target - self.current) < 1e-9:
                self.current = self.target
        return self.current

    def settled(self):
        return self.current == self.target


def positions(depth, rate0, rate1, random0, random1, revision):
    head = round(TAP_MS * 0.001 * RATE)
    two_pi = 2.0 * math.pi
    mod_rate, mod_random = rate0, random0
    log_rate, rnd = Glide(math.log(rate0)), Glide(random0)
    s, c = 0.0, 1.0
    walk = walk_target = 0.0
    countdown = 0
    noise = 1
    out = []
    for n in range(LENGTH):
        if n == CHANGE_AT:
            if revision >= 1:
                log_rate.target = math.log(rate1)
                rnd.target = random1
            else:
                mod_rate, mod_random = rate1, random1
        if revision >= 1:
            if not log_rate.settled():
                value = log_rate.next()
                mod_rate = rate1 if log_rate.settled() else math.exp(value)
            if not rnd.settled():
                mod_random = rnd.next()
        amplitude = (2.0 ** (depth / 1200.0) - 1.0) / (two_pi * mod_rate) * RATE
        step = two_pi * mod_rate / RATE
        ns = s * math.cos(step) + c * math.sin(step)
        nc = c * math.cos(step) - s * math.sin(step)
        norm = 1.5 - 0.5 * (ns * ns + nc * nc)
        s, c = ns * norm, nc * norm
        countdown -= 1
        if countdown <= 0:
            noise = (noise * 1664525 + 1013904223) & 0xFFFFFFFF
            walk_target = (noise >> 8) / 8388608.0 - 1.0
            countdown = max(1, int(RATE / (mod_rate * 4.0)))
        walk += (walk_target - walk) * (mod_rate * 6.0 / RATE)
        motion = (1.0 - mod_random) * s + mod_random * walk
        out.append(head + amplitude * (1.0 + motion))
    return out


def worst_step(p, start):
    y = [0.5 * math.sin(2.0 * math.pi * 1000.0 * (n - p[n]) / RATE) for n in range(len(p))]
    return max(abs(y[n] - y[n - 1]) for n in range(start, len(y)))


tone_step = 2.0 * math.pi * 1000.0 / RATE * 0.5
print(f"tone's own step {tone_step:.4f}")
for name, args in (("Rate 0.8 -> 1.75 Hz, Depth 12 cents, Random 0", (12.0, 0.8, 1.75, 0.0, 0.0)),
                   ("Random 0 -> 1, Depth 30 cents, Rate 0.5 Hz", (30.0, 0.5, 0.5, 0.0, 1.0))):
    w0 = worst_step(positions(*args, 0), 4800)
    w1 = worst_step(positions(*args, 1), 4800)
    print(f"{name}: revision 0 {w0:.4f} ({w0 / tone_step:.2f} x), revision 1 {w1:.4f} ({w1 / tone_step:.2f} x)")
