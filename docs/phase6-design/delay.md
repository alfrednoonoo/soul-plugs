# Phase 6 design note: Soul Delay

**Status: approved (user, 8 December 2026): every recommendation, the layouts and the proposed drops** (`README.md`). No code before it's approved.

This note covers everything approved for Delay that still needs a design:

| Item | What | Kind | How it reaches you |
|---|---|---|---|
| DELAY-S1 | A smooth random drift in Motion | sound fix | revision 2 |
| DELAY-8 | Flutter, per tap (round 1, step 6; raised to medium) | parameter, layout | appended, default 0 % |
| DELAY-S2 | Nudge repeats off the grid | parameter, layout | appended, default off |
| DELAY-11 | Feedback polarity and Stretch (round 1, step 6) | parameter, layout | proposed dropped (D5) |

The reviews: `research/phase6/sound/delay.md` and `research/phase6/delay.md`. Model: `delay-model.py`, beside this note. Mockups: `reference/phase6/85__delay_p6_flutter_mockup.png` (Motion page) and `86__delay_p6_off_grid_mockup.png` (EDIT drawer), drawn by `design/phase6-mockup-src/delay_flutter_mockup.py`.

Delay is at DSP revision 1 (v1.7.5: DELAY-1, 4, 6, 12, CORE-6). S1 makes **revision 2**. Revisions 0 and 1 keep their code, and their legacy render tests prove it. The two parameters default to today's sound. Step 5's DELAY-5 (tape glide cap), 7 (ADAA) and 9 (BBD clock) don't touch Motion and stay as planned.

## 1. DELAY-S1: a smooth random drift (revision 2)

Today Motion's random part draws a new target 4 × Rate times a second and follows it through one one-pole (coefficient 6 × Rate / fs, `DelayDsp.cpp:989-996`). The pitch is the read's slope, so it jumps each time a target is drawn. Revision 2 keeps the same targets and puts a second one-pole after the first, both at twice today's corner (12 × Rate / fs), with a gain on the result.

Model (part 1), Rate 0.8 Hz, Depth 10 cents, Random 100 %, one minute:

| | rms pitch | peak pitch | largest change in a sample | energy above 10 Hz |
|---|---|---|---|---|
| The sine (Random 0) | 7.09 | 10.06 | 0.001 | 0 % |
| Today: one one-pole | 4.02 | 16.36 | 17.7 cents | 6.5 % |
| Two one-poles, gain 1 | 4.08 | 12.12 | 0.008 | 0.2 % |
| **Two one-poles, gain 0.82** | 3.35 | 9.97 | 0.006 | 0.2 % |

**The gain.** Round 2 proposed scaling the walk to the sine's rms pitch, but that would put its peaks near 21 cents, twice Depth. The gain is set instead so the peak stays within 10 % of Depth: 0.82, the largest peak over ten one-minute runs landing at 1.1 × Depth. It holds from Rate 0.1 Hz (peak 8.8 cents) to 10 Hz (10.8). The walk then stays within ±0.78, inside the ±1 the read's centre allows. So Random 100 % is a little calmer on average than today's (3.35 against 4.02 cents rms) but never jumps, and it never goes past Depth.

**Cost.** One more one-pole per tap per sample while Motion is on: under +0.005x Comp a tap.

**A/B.** A sustained synth pad and a vocal through the Tape Echo preset (Depth 12 cents, Rate 0.6 Hz, Random 30 %), and again at Random 100 %.

**Tests.** No pitch change over 1 cent in a sample at Random 100 %, Depth 10; the peak pitch within 10 % of Depth from Rate 0.1 to 10 Hz; Random 0 renders the sine bit for bit; revisions 0 and 1 render unchanged.

## 2. DELAY-8: Flutter

**Parameter.** Per tap, `t<n>flutter` ("Flutter"), 0 to 100 %, default 0, appended after the existing per-tap parameters. 0 is today's sound, bit for bit.

**DSP.** Each tap gets its own seeded white noise, run through the same band-pass twice (8 Hz, Q 0.7: 12 dB an octave each side), scaled so Flutter 100 % is 3 cents rms, and soft-limited at 12 cents (`12 tanh(p / 12)`). That pitch is added to Motion's and moves both channels together, as a capstan does. It runs at about 3 kHz (every 16 samples at 48 kHz, the count scaled with the rate) and is interpolated in between.

Model (part 2), ten minutes:
- the pitch's spectrum peaks at 8.7 Hz, with 77 % of its energy in 5 to 15 Hz (round 1's band), 0.1 % under 2 Hz and 2.3 % above 30 Hz. One band-pass alone left 23 % above 30 Hz, which sounds like grit rather than flutter;
- peaks reach 13.6 cents before the limit, which acts 0.01 % of the time;
- the read moves at most 21.5 samples at 48 kHz (0.45 ms) either way. So each tap's read gets a lead of 0.5 ms × Flutter, glided with Flutter's smoother, so the read never comes ahead of the write. At Flutter 0 the lead is 0 and the tap's time is exact.

Wow is Motion's Rate, Depth and Random, as today. Round 1's other half of the item, wow that follows the delay time, is left out: Rate already sets it, and tying it to the time would change the sound of every tap whose time moves (D4).

**Cost.** Two biquads every 16 samples per tap with Flutter on: negligible.

**Layout (mockup 85).** A small knob, "Flutter", in the Motion page's Character card, right of Amount, in the 64 px that's free today: tap editor (controlsCardX + 78, cardY + 58, 62, 78), the same size and style as Amount. Nothing moves and the window doesn't grow. Tooltip: "Fast tape speed flutter, 5 to 15 times a second, on top of the wow set by Rate and Depth."

**A/B.** A piano and a vocal through Tape Echo, Flutter 0, 30 and 100 %.

**Tests.** The pitch's spectrum peaks between 5 and 15 Hz; Flutter 0 bit-identical; no read ahead of the write at Flutter 100 % over 10 minutes at 44.1 to 192 kHz.

## 3. DELAY-S2: nudge repeats off the grid

**Parameter.** Global, `offGrid` ("Nudge repeats off the grid"), a toggle, default off, appended. Off is today's sound, bit for bit.

**DSP.** With it on, each tap's time in samples moves to the nearest prime count, never by more than 1 ms. Repeats of different taps then never land on the same sample, so stacked taps on the grid don't build into one loud, flanged click. The change is worked out when the tap's target time changes, so a glide or a time change goes through today's smoothing as before.

Model (part 3), 48 kHz, taps at 1/8, 1/4, 3/8 and 1/2 at 120 BPM, plus a 30 ms tap:

| Tap | Samples | Moved | Off the grid after 4 s |
|---|---|---|---|
| 250 ms | 12000 → 12007 | +0.15 ms | +2.19 ms (15 repeats) |
| 500 ms | 24000 → 24001 | +0.02 ms | +0.15 ms |
| 750 ms | 36000 → 35999 | −0.02 ms | −0.10 ms |
| 1000 ms | 48000 → 48017 | +0.35 ms | +1.06 ms |
| 30 ms | 1440 → 1439 | −0.02 ms | −2.77 ms (133 repeats) |

Within the first 4 s, repeats of two or more taps share a sample 11 times today and never nudged. The drift stays under 3 ms over 4 s, below what reads as off the beat.

**Layout (mockup 86).** A checkbox in the EDIT drawer under the Ducking group, at drawer (340, 178, 240, 20), in empty space. Tooltip: "Moves each tap a fraction of a millisecond so the repeats of different taps never land together: a smoother wash when several taps sit on the grid."

**A/B.** A snare through the four taps with Feedback 50 %, and a short 30 ms tap with Feedback 80 %.

**Tests.** No two taps' repeats on the same sample in the first 4 s; no tap moved more than 1 ms at 44.1 to 192 kHz; off bit-identical.

## 4. DELAY-11

Feedback polarity would need a per-tap switch, and there's no free place for one near Feedback on the Tone page (Reverse's switch sits under it). Stretch is L effort, reusing the pitch shifter to hold pitch while the time moves, and round 1 rated it low. Proposed: dropped from Phase 6 (D5).

## 5. Decisions for you

- **D1. S1's gain holds the peak at Depth** (recommended), leaving Random 100 % a little calmer than today on average, instead of round 2's matching of the sine's rms, which doubles the peak.
- **D2. Flutter at 3 cents rms at 100 %,** centred at 8 Hz, as a knob beside Amount (mockup 85).
- **D3. Off the grid** as a global checkbox in the drawer (mockup 86), nearest prime within 1 ms.
- **D4. No wow tied to the delay time.**
- **D5. DELAY-11 dropped.**

## 6. Order of work and release

One push: revision 2's walk, Flutter, off the grid, their controls, tests, manual and checklist. Then the A/Bs on your clips.

## As built (10 December 2026, branch `p6-delay-rev`)

One push, as section 6 says. Code: `plugins/delay/src/DelayDsp.*`, `DelayProcessor.*`, `DelayEditor.*`. Tests: `tests/DelayRound2Tests.cpp`. A/B file: `docs/research/phase6/ab/delay-round2.json` (`"old": 1`; Flutter and off the grid are settings, judged in REAPER).

- **S1:** revision 2 runs the same targets through two one-poles at 12 x Rate / fs. **The gain is 0.81, not 0.82:** the note's 0.82 came from numpy's noise; with the engine's own noise (an LCG from seed 1) a scratch model of the exact code peaks at 11.07 to 11.09 cents with 0.82 (Depth 10, Rate 0.3 to 10 Hz, one minute), 1.107 x Depth, and at 10.94 with 0.81, inside D1's 10 %. Largest pitch change in a sample: 0.006 cents at 0.8 Hz, 0.085 at 10 Hz. Random 0 renders the sine to the bit.
- **Flutter:** as section 2, with the displacement integrated per step with a 1 s leak (the model removed drift with a 1 s moving average). With the engine's noise the displacement reaches 5 to 6.4 samples at 48 kHz (the model's 21.5 came from its drift removal), well inside the 24-sample lead, and the clamp at ±lead never acts in ten minutes. Rms 2.83 cents (the soft limit and the band-pass's shape), Welch peak 7.5 Hz, 76 % of the energy in 5 to 15 Hz, 2.3 % above 30 Hz. The per-tap seeds differ, so taps flutter apart.
- **Off the grid:** the model's table to the sample (12007, 24001, 35999, 48017, 1439 at 48 kHz); repeats of the five taps share no sample in 4 s at 44.1 to 192 kHz (today 11 at 48 kHz).
- **Layout:** Flutter at (controlsCardX + 78, cardY + 58, 62, 78) in Amount's style; the checkbox at drawer (340, 178, 240, 20). The Motion screenshot's Flutter shows 0 %, as mockup 85.
- **CPU:** `delay round 2 cpu measurement` (four Tape taps, Random 100 %: revision 1, revision 2, + Flutter, + off the grid). Figures to come from the run.
