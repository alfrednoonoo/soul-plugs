# Soul Harmony design model (docs/phase6-design/harmony.md). Run: python harmony-model.py
# Part 1, S1: Humanize's timing. Today each voice's lag target follows a smooth random curve (a value every
#         1/0.7 s, cosine-interpolated, +-10 ms x Humanize), through a 30 ms smoother: a moving delay is a
#         pitch change. Revision 1 draws the value at each voiced run's start and holds it through the run,
#         moving to the next one between runs. Over a 3 s held note with 0.25 s gaps: the voice's pitch
#         error from the timing (cents, peak), and the spread of onsets across runs.
# Part 2, S3: Follow vibrato. A lead singing A3 with a 5.5 Hz, +-50 cent vibrato, then a two-semitone
#         step, then a 150 ms glide of one semitone. The voice gets offset - (1 - Follow) x (sung - ref),
#         where ref is (a) the 200 ms mean Harmony already keeps as its centre, (b) a 2 Hz two-pole low-pass
#         of the sung pitch, or (c) the same low-pass snapped to the sung pitch on a new note. At Follow 0:
#         the vibrato left in the voice, and the voice's worst error against the lead's note after the
#         step and through the glide (what the listener hears as the voice lagging the tune).
import math
import numpy as np

HOP = 1.0 / 1000.0      # the model's control rate (Harmony's hop is about 1.3 ms)

def smooth_random(t, seed, hz=0.7):
    rng = np.random.default_rng(seed)
    vals = rng.uniform(-1, 1, int(t[-1] * hz) + 3)
    pos = t * hz
    i = np.floor(pos).astype(int); f = pos - i
    b = 0.5 - 0.5 * np.cos(math.pi * f)
    return vals[i] + (vals[i + 1] - vals[i]) * b

def one_pole(x, ms):
    k = 1 - math.exp(-HOP / (ms / 1000)); y = np.empty_like(x); s = x[0]
    for i, v in enumerate(x):
        s += k * (v - s); y[i] = s
    return y

def part1():
    print("Part 1. Humanize 100 %: a voice's pitch error from its moving timing (3 s notes, 0.25 s gaps, 40 s)")
    t = np.arange(0, 40, HOP)
    voiced = (t % 3.25) < 3.0
    errs = {}
    for name in ("today", "revision 1"):
        worst = []; onsets = []
        for v in range(3):
            drift = smooth_random(t, 11 + v)
            if name == "revision 1":
                held = np.empty_like(drift); cur = drift[0]
                for i in range(len(t)):
                    if voiced[i] and (i == 0 or not voiced[i - 1]):
                        cur = drift[i]          # drawn at the run's start
                    held[i] = cur if voiced[i] else drift[i]   # between runs it moves on
                drift = held
            lag = one_pole(10.0 * drift, 30.0)          # ms
            speed = 1 - np.diff(lag) / 1000 / HOP       # the read's speed
            cents = 1200 * np.log2(speed)
            mask = voiced[1:] & voiced[:-1]
            # skip the first 60 ms of each run (the smoother settling, while the voice fades in)
            runstart = np.zeros_like(mask)
            for i in range(1, len(mask)):
                if voiced[i] and not voiced[i - 1]:
                    runstart[i:i + 60] = True
            worst.append(np.max(np.abs(cents[mask & ~runstart])))
            starts = [lag[i + 5] for i in range(1, len(t) - 5) if voiced[i] and not voiced[i - 1]]
            onsets.append(np.std(starts))
        print(f"  {name:10s}: pitch error during held notes, worst voice {max(worst):5.1f} cents; onset spread (sd) {np.mean(onsets):4.1f} ms")
    print("  (the pitch drift itself, +-12 cents x Humanize, is separate and unchanged)")

def lp2(x, hz):
    k = 1 - math.exp(-2 * math.pi * hz * HOP)
    a = b = x[0]; y = np.empty_like(x)
    for i, v in enumerate(x):
        a += k * (v - a); b += k * (a - b); y[i] = b
    return y

def part2():
    print("\nPart 2. Follow vibrato at 0 %: a lead with 5.5 Hz +-50 cent vibrato, a 2 st step at 1 s, a 1 st glide over 150 ms at 2 s")
    t = np.arange(0, 3, HOP)
    note = np.where(t < 1.0, 0.0, 2.0)
    note = note + np.clip((t - 2.0) / 0.15, 0, 1)
    sung = note + 0.5 * np.sin(2 * math.pi * 5.5 * t)
    refs = {}
    n = int(0.2 / HOP); c = np.convolve(sung, np.ones(n) / n)[: len(t)]
    c[:n] = np.cumsum(sung[:n]) / np.arange(1, n + 1)
    refs["(a) 200 ms mean (today's centre)"] = c
    refs["(b) 2 Hz two-pole low-pass"] = lp2(sung, 2.0)
    snapped = np.empty_like(sung); k = 1 - math.exp(-2 * math.pi * 2.0 * HOP); a = b = sung[0]; last = round(note[0])
    for i, v in enumerate(sung):
        nn = round(note[i])          # the scale chooser's note (the model knows it; the DSP has sungIndex)
        if nn != last:
            a = b = v; last = nn
        a += k * (v - a); b += k * (a - b); snapped[i] = b
    refs["(c) low-pass, snapped on a new note"] = snapped
    for name, ref in refs.items():
        voice = sung - (sung - ref)          # Follow 0: the voice's own pitch, before its interval
        vib = voice[(t > 0.5) & (t < 0.95)]
        resid = (vib.max() - vib.min()) / 2 * 100
        step = np.max(np.abs((voice - note)[(t >= 1.0) & (t < 1.5)])) * 100
        glide = np.max(np.abs((voice - note)[(t >= 2.0) & (t < 2.6)])) * 100
        print(f"  {name:38s} vibrato left +-{resid:4.1f} cents; after the step, worst {step:5.0f} cents off; through the glide {glide:4.0f}")
    print("  (Follow 100 % is today: the voice carries the full +-50 cents and tracks every note)")

if __name__ == "__main__":
    part1(); part2()
