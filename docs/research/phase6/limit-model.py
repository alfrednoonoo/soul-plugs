"""P6-LIMIT-1 model: TruePeakLimiter's linked path (sample peaks), v1.7.4 against the fix.

A line-by-line port of fancy-core's TruePeakLimiter (linked, True peak off, aligned sample) at
Limit's base-rate settings, fed the dense test mix of tests/LimitTests.cpp pushed 12 dB, with
Lookahead moved every 256-sample chunk as LimitDsp calls setSettings. It prints the largest
|delayed x gain| before the core's clamp, in dB over the ceiling (1.0).

The fix (revision 1): the gain-delay line is always written; on a reshape the gain is held, for
maxWindow samples, at or under the smallest gain still pending: the smallest computed gain in the
line and the pipelines' releasing gains. Every pending peak's covering gain is one of those.

Run: python docs/research/phase6/limit-model.py
"""
import math
import random

RATE = 48000.0


class SlidingMinimum:
    def __init__(self, capacity):
        self.capacity = capacity
        self.values = [1.0] * capacity
        self.indices = [0] * capacity
        self.head = self.tail = 0

    def push(self, value, index, length):
        while self.head != self.tail:
            last = (self.capacity if self.tail == 0 else self.tail) - 1
            if self.values[last] < value:
                break
            self.tail = last
        self.values[self.tail] = value
        self.indices[self.tail] = index
        self.tail += 1
        if self.tail == self.capacity:
            self.tail = 0
        while index - self.indices[self.head] > length:
            self.head += 1
            if self.head == self.capacity:
                self.head = 0
        return self.values[self.head]


class MovingAverage:
    def __init__(self, maximum):
        self.line = [1.0] * max(1, maximum)
        self.sum = 1.0
        self.length = 1
        self.position = 0

    def start(self, length, value):
        self.length = max(1, min(length, len(self.line)))
        for i in range(self.length):
            self.line[i] = value
        self.sum = value * self.length
        self.position = 0

    def push(self, value):
        self.sum += value - self.line[self.position]
        self.line[self.position] = value
        self.position += 1
        if self.position >= self.length:
            self.position = 0
        return self.sum / self.length


class Limiter:
    def __init__(self, max_window, window, shape, release_ms, auto_release, fixed):
        self.fixed = fixed
        self.max_window = max_window
        self.window = window
        self.shape = shape
        self.interp = 8
        self.lookahead = max_window + self.interp
        self.release = 1.0 - math.exp(-1.0 / (release_ms / 1000.0 * RATE))
        slow_ms = min(8.0 * release_ms, 2000.0)
        self.slow_release = 1.0 - math.exp(-1.0 / (slow_ms / 1000.0 * RATE))
        self.sustain = [1.0 - math.exp(-1.0 / (0.3 * RATE)), 1.0 - math.exp(-1.0 / (0.02 * RATE))]
        self.long_hold = max(max_window, round(0.03 * RATE))
        self.auto = auto_release
        self.short = SlidingMinimum(max_window + 3)
        self.long = SlidingMinimum(self.long_hold + 2)
        self.stages = [MovingAverage(max_window) for _ in range(3)]
        self.releasing = self.slow = 1.0
        self.sustained = self.recent = 0.0
        self.history = [0.0] * 16
        self.hpos = 0
        self.delay = [0.0] * (self.lookahead + 1)
        self.dpos = 0
        self.gdelay = [1.0] * (max_window + 1)
        self.gpos = 0
        self.index = 0
        self.last_gain = 1.0
        self.hold_value = 1.0
        self.hold_until = -1
        self.configure(1.0)

    def configure(self, value):
        w = self.window
        if self.shape == "punchy":
            span = max(2, round(0.6 * w) + 1)
            self.stages[0].start(span // 2, value)
            self.stages[1].start(span - span // 2, value)
        else:
            span = w + 2
            self.stages[0].start(span // 3, value)
            self.stages[1].start(span // 3, value)
            self.stages[2].start(span - 2 * (span // 3), value)

    def set_window(self, window, shape):
        window = min(max(1, window), self.max_window)
        if window == self.window and shape == self.shape:
            return
        if self.fixed:
            # Every gain computed in the last maxWindow + 1 samples, and the releasing gain, which
            # is already at or under every peak still in the hold.
            pending = min(min(self.gdelay), self.releasing)
            self.hold_value = min(self.hold_value, pending) if self.index <= self.hold_until else pending
            self.hold_until = self.index + self.max_window
        self.window = window
        self.shape = shape
        self.configure(self.last_gain)

    def step(self, required):
        held = self.short.push(required, self.index, self.window)
        self.releasing = min(held, self.releasing + self.release * (1.0 - self.releasing))
        if not self.auto:
            return self.releasing
        long_held = self.long.push(required, self.index, self.long_hold)
        self.slow = min(long_held, self.slow + self.slow_release * (1.0 - self.slow))
        depth = 1.0 - held
        self.sustained += (depth - self.sustained) * self.sustain[0]
        self.recent += (depth - self.recent) * self.sustain[1]
        weight = min(max(self.sustained / self.recent, 0.0), 1.0) if self.recent > 1e-9 else 0.0
        return self.releasing + (self.slow - self.releasing) * weight

    def smooth(self, value):
        if self.shape == "punchy":
            return self.stages[1].push(self.stages[0].push(value))
        return self.stages[2].push(self.stages[1].push(self.stages[0].push(value)))

    def process(self, x):
        self.history[self.hpos] = x
        centred = abs(self.history[(self.hpos + 16 - self.interp) % 16])
        self.hpos = (self.hpos + 1) % 16
        required = 1.0 / centred if centred > 1.0 else 1.0
        gain = self.smooth(self.step(required))
        self.index += 1
        wait = self.max_window - self.window
        size = self.max_window + 1
        if wait > 0 or self.fixed:
            read = (self.gpos + size - wait) % size
            self.gdelay[self.gpos] = gain
            gain = self.gdelay[read]
            self.gpos = (self.gpos + 1) % size
        if self.fixed and self.index - 1 <= self.hold_until:
            gain = min(gain, self.hold_value)
        self.last_gain = gain
        nxt = self.dpos + 1
        if nxt > self.lookahead:
            nxt = 0
        self.delay[self.dpos] = x
        delayed = self.delay[nxt]
        self.dpos = nxt
        return delayed * gain


def dense_mix(n, seed=7):
    rnd = random.Random(seed)
    coefficient = 1.0 - math.exp(-2.0 * math.pi * 10000.0 / RATE)
    s0 = s1 = 0.0
    out = []
    for i in range(n):
        t = i / RATE
        white = rnd.gauss(0.0, 0.1) * (1.0 if (i // 2205) % 3 == 0 else 0.3)
        s0 += (white - s0) * coefficient
        s1 += (s0 - s1) * coefficient
        out.append(0.2 * math.sin(2 * math.pi * 55 * t) + 0.15 * math.sin(2 * math.pi * 1250 * t)
                   + 0.1 * math.sin(2 * math.pi * 7300 * t) + 2.0 * s1)
    return out


def run(fixed, shape, release_ms, auto, schedule, x, push_db=12.0):
    max_window = 240
    lim = Limiter(max_window, schedule(0), shape, release_ms, auto, fixed)
    gain = 10 ** (push_db / 20)
    worst = 0.0
    for start in range(0, len(x), 256):
        lim.set_window(schedule(start // 256), shape)
        for i in range(start, min(start + 256, len(x))):
            worst = max(worst, abs(lim.process(x[i] * gain)))
    return 20 * math.log10(worst)


def main():
    x = dense_mix(int(RATE * 1.5))
    rnd = random.Random(3)
    jumps = [rnd.choice([5, 48, 96, 150, 240]) for _ in range(400)]
    schedules = {
        "sweep 0.1-5 ms": lambda k: max(1, round((0.1 + 4.9 * (0.5 - 0.5 * math.cos(k * 0.21))) / 1000 * RATE)),
        "jumps": lambda k: jumps[k],
        "static 2 ms": lambda k: 96,
    }
    styles = [("clean", "smooth", 80.0), ("punchy", "punchy", 80.0), ("dense", "smooth", 40.0)]
    print("peak before the clamp, dB over the ceiling (v1.7.4 / fixed)")
    for name, schedule in schedules.items():
        for style, shape, release in styles:
            for auto in (True, False):
                old = run(False, shape, release, auto, schedule, x)
                new = run(True, shape, release, auto, schedule, x)
                print(f"{name:15s} {style:6s} auto={'on ' if auto else 'off'}  {old:+7.3f}  {new:+7.3f}")


if __name__ == "__main__":
    main()
