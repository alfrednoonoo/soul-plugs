"""Phase 6, P6-DS-11: Threshold (and Range) smoothed over 20 ms in the de-esser engine.

A line-by-line model of fancy::dsp::DeEsser's detector, gain computer and follower for the test
in tests/DsP6Tests.cpp: Wide mode, a steady 6 kHz sine at -12 dBFS on the sidechain (Detector
Sidechain L+R, absolute), a constant 0.5 on the main input, so the output is 0.5 x the gain.
Threshold is automated from -10 to -40 dB in steps once per 1024-sample host block over 1 s,
then held. Revision 0 uses each block's Threshold at once; revision 1 smooths it (one-pole,
20 ms, as fancy::dsp::Smoother). Printed: the gain's largest change from one sample to the next,
in dB, while the Threshold moves, and the final reduction (both must agree once settled).

Run: python docs/research/phase6/ds-model.py
"""
import math

RATE = 48000.0
BLOCK = 1024
FREQ, WIDTH = 6200.0, 1.0
RANGE = -30.0
ATTACK_MS, RELEASE_MS = 0.5, 60.0
RATIO_SLOPE, KNEE = 0.875, 6.0


def time_coefficient(ms):
    samples = ms * 0.001 * RATE
    return 1.0 - math.exp(-1.0 / samples) if samples > 0 else 1.0


def q_for_width(octaves):
    ratio = 2.0 ** octaves
    return math.sqrt(ratio) / (ratio - 1.0)


def compute_reduction(level, threshold):
    over = level - threshold
    half = 0.5 * KNEE
    if over <= -half:
        return 0.0
    if over >= half:
        return RATIO_SLOPE * over
    x = over + half
    return RATIO_SLOPE * x * x / (2.0 * KNEE)


def run(revision):
    g = math.tan(math.pi * FREQ / RATE)
    k = 1.0 / q_for_width(WIDTH)
    a1 = 1.0 / (1.0 + g * (g + k))
    a2 = g * a1
    a3 = g * a2
    ic1 = ic2 = 0.0

    attack, release = time_coefficient(ATTACK_MS), time_coefficient(RELEASE_MS)
    smooth = time_coefficient(20.0)
    hold_samples, fall = 0.001 * RATE, 20.0 / RATE
    peak, hold_left = -200.0, 0
    envelope = 0.0
    threshold_now = -10.0

    total = int(1.5 * RATE)
    sweep_end = int(1.0 * RATE)
    gains = []

    for n in range(total):
        block = n // BLOCK
        # The host's value for this block: -10 to -40 dB over the first second, then -40.
        target = max(-40.0, -10.0 - 30.0 * (block * BLOCK) / sweep_end)

        if revision >= 1:
            if threshold_now != target:
                previous = threshold_now
                threshold_now += (target - threshold_now) * smooth
                if threshold_now == previous or abs(target - threshold_now) < 1e-9:
                    threshold_now = target
            threshold = threshold_now
        else:
            threshold = target

        x = 0.251188643 * math.sin(2.0 * math.pi * 6000.0 * n / RATE)   # -12 dBFS
        v3 = x - ic2
        v1 = a1 * ic1 + a2 * v3
        v2 = ic2 + a2 * ic1 + a3 * v3
        ic1, ic2 = 2.0 * v1 - ic1, 2.0 * v2 - ic2
        magnitude = abs(k * v1)
        db = 20.0 * math.log10(magnitude) if magnitude > 1e-10 else -200.0

        if db >= peak:
            peak, hold_left = db, int(hold_samples)
        elif hold_left > 0:
            hold_left -= 1
        else:
            peak = max(db, peak - fall)

        reduction = min(compute_reduction(peak, threshold), -RANGE)
        reduction = max(0.0, reduction)
        if reduction > envelope:
            envelope += attack * (reduction - envelope)
        else:
            envelope += release * (reduction - envelope)

        gains.append(-envelope)

    # Skip the first 50 ms (the detector settling at the first Threshold).
    start = int(0.05 * RATE)
    steps = [abs(gains[i] - gains[i - 1]) for i in range(start + 1, sweep_end + int(0.1 * RATE))]
    return max(steps), gains[-1]


for revision in (0, 1):
    largest, final = run(revision)
    print(f"revision {revision}: largest step {largest:.4f} dB per sample; settled gain {final:.4f} dB")
