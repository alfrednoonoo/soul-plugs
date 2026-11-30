"""P6-GATE-2 and P6-GATE-3 model: Soul Gate's Level detector, v1.7.4 against revision 1.

A port of GateDsp's one-band path (filters off, RMS size 0, linked, no lookahead): the detector
level |x|^2 in dB, the state machine (Threshold, Hysteresis, Hold, re-arming) and the expander
(Ratio < inf, attack and release in dB). Revision 1 runs both on a held level: the largest mean
square of the last 25 ms (it bridges the zero crossings of |x|^2 down to 20 Hz), with the gate's own
Hold, and the expander's hold, shortened by 25 ms, so the total hold is max(Hold, 25 ms).

GATE-2: a 60 Hz tone whose level drifts +-1 dB around Threshold, Hysteresis -6 dB: the events the
machine sends (opened, retriggered, shut), at Hold 2 ms and 20 ms.
GATE-3: a 50 Hz tone 5 dB under Threshold, Ratio 2:1, Attack 0.5 ms, Release 100 and 20 ms: the
output's THD over the last second.

Run: python docs/research/phase6/gate-model.py
"""
import math
from collections import deque

import numpy as np

RATE = 48000.0


class Machine:
    CLOSED, OPENING, OPEN, HOLD, CLOSING = range(5)

    def __init__(self):
        self.state = self.CLOSED
        self.position = 0.0
        self.hold_left = 0
        self.armed = True

    def step(self, over_open, over_close, attack, release, hold):
        if not over_open:
            self.armed = True
        trigger = self.armed and over_open
        s = self.state
        if s == self.CLOSED:
            if trigger:
                self.state, self.armed = self.OPENING, False
                return "opened"
        elif s == self.CLOSING:
            if trigger:
                self.state, self.armed = self.OPENING, False
                return "retriggered"
            self.position -= release
            if self.position <= 0.0:
                self.position, self.state = 0.0, self.CLOSED
                return "shut"
        elif s == self.OPENING:
            self.position += attack
            if self.position >= 1.0:
                self.position, self.state = 1.0, self.OPEN
        elif s == self.OPEN:
            if not over_close:
                self.state, self.hold_left = self.HOLD, hold
        elif s == self.HOLD:
            if trigger:
                self.state, self.armed = self.OPEN, False
            elif over_close:
                self.state = self.OPEN
            else:
                self.hold_left -= 1
                if self.hold_left <= 0:
                    self.state = self.CLOSING
        return None


class SlidingMax:
    def __init__(self, length):
        self.length = length
        self.q = deque()

    def push(self, value, index):
        while self.q and self.q[-1][0] <= value:
            self.q.pop()
        self.q.append((value, index))
        while index - self.q[0][1] >= self.length:
            self.q.popleft()
        return self.q[0][0]


def db(ms):
    return 10.0 * math.log10(max(ms, 1e-30))


def run(x, revised, threshold=-20.0, hysteresis=-6.0, hold_ms=20.0, attack_ms=0.5, release_ms=100.0, ratio=None):
    window = round(0.025 * RATE)
    hold = round(hold_ms * 0.001 * RATE)
    fade = max(1, int(min(32.0, round(0.0005 * RATE))))
    attack_samples = max(fade, attack_ms * 0.001 * RATE)
    release_samples = max(fade, release_ms * 0.001 * RATE)
    exp_attack = 1.0 - math.exp(-1.0 / attack_samples)
    exp_release = 1.0 - math.exp(-1.0 / release_samples)
    extra = max(0, hold - window) if revised else hold
    machine = Machine()
    held = SlidingMax(window)
    expander = 0.0
    exp_held, exp_left = -1e300, 0
    events = []
    out = np.zeros(len(x))
    for n, v in enumerate(x):
        ms = v * v
        if revised:
            ms = held.push(ms, n)
        level = db(ms)
        event = machine.step(level >= threshold, level >= threshold + hysteresis,
                             1.0 / attack_samples, 1.0 / release_samples, extra)
        if event:
            events.append(event)
        if ratio is not None:
            target = max(-120.0, min(0.0, (level - threshold) * (ratio - 1.0)))
            if revised:
                if target >= exp_held:
                    exp_held, exp_left = target, extra
                elif exp_left > 0:
                    exp_left -= 1
                    target = exp_held
                else:
                    exp_held = target
            expander += (target - expander) * (exp_attack if target > expander else exp_release)
            out[n] = v * 10.0 ** (expander / 20.0)
    return events, out


def thd_db(y, f0):
    y = y[-int(RATE):]
    spectrum = np.abs(np.fft.rfft(y * np.hanning(len(y))))
    bin0 = int(round(f0 * len(y) / RATE))
    power = lambda k: np.sum(spectrum[max(0, k - 3):k + 4] ** 2)
    fundamental = power(bin0)
    harmonics = sum(power(bin0 * h) for h in range(2, 20))
    return 10.0 * math.log10(max(harmonics, 1e-300) / fundamental)


def main():
    t = np.arange(int(2.0 * RATE)) / RATE
    hover = 10.0 ** ((-20.0 + np.sin(2 * np.pi * 0.5 * t)) / 20.0)
    tone = hover * np.sin(2 * np.pi * 60.0 * t)
    print("GATE-2: 60 Hz tone at Threshold +-1 dB, Hysteresis -6 dB, 2 s")
    for hold_ms in (2.0, 20.0):
        for revised in (False, True):
            events, _ = run(tone, revised, hold_ms=hold_ms)
            counts = {k: events.count(k) for k in ("opened", "retriggered", "shut")}
            print(f"  Hold {hold_ms:4.0f} ms, {'revision 1' if revised else 'v1.7.4    '}: {counts}")

    print("GATE-3: 50 Hz tone 5 dB under Threshold, Ratio 2:1, Attack 0.5 ms, THD of the last second")
    x = 10.0 ** (-25.0 / 20.0) * np.sin(2 * np.pi * 50.0 * np.arange(int(2.0 * RATE)) / RATE)
    for release_ms in (100.0, 20.0):
        for revised in (False, True):
            _, y = run(x, revised, release_ms=release_ms, ratio=2.0)
            gain_db = 20 * math.log10(np.max(np.abs(y[-int(RATE):])) / 10.0 ** (-25.0 / 20.0))
            print(f"  Release {release_ms:4.0f} ms, {'revision 1' if revised else 'v1.7.4    '}: THD {thd_db(y, 50.0):8.1f} dB, gain {gain_db:+.2f} dB")


if __name__ == "__main__":
    main()
