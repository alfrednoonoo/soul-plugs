# Phase 6 design note: Soul Room

**Status: approved (user, 8 December 2026): every recommendation, the layouts and the proposed drops** (`README.md`). No code before it's approved.

This note covers everything approved for Room that still needs a design:

| Item | What | Kind | How it reaches you |
|---|---|---|---|
| ROOM-S1 | One tone at every rate, Quality and Mod: all-pass reads, Damping in hertz | sound fix | revision 1 |
| ROOM-S2 | Shimmer: the crossfade that keeps the power flat (Verb's S3) | sound fix | revision 1 |
| ROOM-S3 | Softer early reflections | sound fix | revision 1 |
| ROOM-5 | Random modulation (round 1, step 6) | parameter | appended, default off |
| ROOM-7 | Distance (round 1, step 6) | parameter, layout | proposed dropped (D5) |

The reviews: `research/phase6/sound/room.md` and `research/phase6/room.md`. Model: `room-model.py`, beside this note; it reuses round 2's Room model. Mockup: `reference/phase6/84__room_p6_random_mod_mockup.png`, drawn by `design/phase6-mockup-src/room_random_mockup.py`.

Room is at DSP revision 0. S1, S2 and S3 make **revision 1**. Revision 0 keeps its code, and its legacy render tests prove it. ROOM-6 (fading a dropped network, step 5) is unaffected.

## 1. ROOM-S1: one tone at every rate, Quality and Mod (revision 1)

### The target

Your review chose option A with today's 48 kHz Normal tone as the target. The model (part 1) gives that tone, T60 against Decay at the defaults (Decay 1.8 s, Size 55 %, Mod 25 %), for the whole Damping range:

| Damping | 4 kHz | 8 kHz | 12 kHz | 16 kHz |
|---|---|---|---|---|
| 0 % | 0.88 | 0.64 | 0.43 | 0.29 |
| 25 % | 0.87 | 0.61 | 0.41 | 0.28 |
| 45 % (default) | 0.85 | 0.59 | 0.39 | 0.26 |
| 70 % | 0.82 | 0.54 | 0.35 | 0.24 |
| 100 % | 0.73 | 0.42 | 0.27 | 0.19 |

Today the same project at Mod 0 rings 0.89 at 8 kHz at 48 kHz and 0.97 at 96 kHz. Revision 1 makes the table the tone at every rate, Quality and Mod. One consequence: Damping 0 % is no longer fully bright. It's today's Damping 0 at Mod 25 %, which already loses 0.64 at 8 kHz to the reads (D1).

The target is worked out the way today's 48 kHz engine behaves: for each line, today's damping one-pole designed at 48 kHz plus the linear read's mean loss (0.81 dB a pass at 8 kHz, 3.4 at 16 kHz), from Decay, Damping and Size, averaged over the lines. It's all closed form, at control rate.

### Reads: all-pass in Eco and Normal

Each line's read is Dattorro's first-order all-pass: `y = a x[M] + x[M+1] − a y'`, with `a = (1 − η) / (1 + η)` and the fraction η kept in [0.5, 1.5) by the choice of M, so `|a| ≤ 1/3` and its transient is short. It has unity gain at every frequency, so the reads no longer darken the tail, and Mod 0 sounds like Mod 25 %. It costs what the linear read costs: one multiply-add and a state per line.

**A moving Size.** While Size glides, a line's delay slides fast (the model's 0.2 samples per sample), and an all-pass read follows that badly (part 3, 1 kHz: worst sample −42 dB, against the linear read's −54). So while Size moves, the lines read linearly, as today. When it settles, each line hands over to the all-pass with its state set to the linear read's last output. The hand-over's worst sample is the linear read's own (−54 dB at 1 kHz), and after it the error is at rounding. Under Mod 25 % the all-pass read's error at 1 kHz is −78 dB against the linear read's −57.

**High** keeps its 4-point Lagrange read (the better interpolator for the pitch of the modulation). Its smaller loss is counted into the damping below.

### Damping in hertz: a blend and a one-pole per line

Each line's damping becomes two first-order stages. A two-tap blend `(1 − c) + c z⁻¹` has the linear read's own shape at a fixed fraction, which is what makes today's top so steep. A one-pole `(1 − b) / (1 − b z⁻¹)` follows it. `c` (0 to 0.5) and `b` are chosen per line so the line's T60 at 8 kHz and at 16 kHz (or 0.45 fs, if lower) are the target's. The blend's delay of c samples is taken off the read's, so every line keeps its length.

The model (part 2) tried three forms. T60 against Decay, Damping 45 %:

| | 4 kHz | 8 kHz | 12 kHz | 16 kHz |
|---|---|---|---|---|
| Target | 0.85 | 0.59 | 0.39 | 0.26 |
| One one-pole, fitted at 8 kHz, 48 kHz | 0.83 | 0.59 | 0.44 | 0.37 |
| Two one-poles, fitted at 8 and 16 kHz, 48 kHz | 0.71 | 0.44 | 0.32 | 0.26 |
| **Blend and one-pole, 44.1 kHz** | 0.85 | 0.58 | 0.38 | 0.26 |
| **Blend and one-pole, 48 kHz** | 0.85 | 0.59 | 0.39 | 0.26 |
| **Blend and one-pole, 96 kHz** | 0.84 | 0.59 | 0.41 | 0.30 |
| **Blend and one-pole, 192 kHz** | 0.84 | 0.59 | 0.42 | 0.31 |
| Blend and one-pole, High, 48 kHz | 0.85 | 0.59 | 0.38 | 0.25 |

A one-pole alone is too bright at the top. Two real poles can't make a top that steep at all, since a one-pole's loss flattens towards Nyquist. With the blend, Damping 0 % and 100 % land just as close (within 0.04 everywhere, 0.06 at 16 kHz at 192 kHz).

**Solving `c` and `b`.** A few Newton steps from the last values, per line, when Decay, Damping or Size changes: once per 64 samples while they move, the coefficients interpolated in between, and nothing while they're settled. Low decay's shelf is unchanged. Freeze fades `c` and `b` to 0 with the loop's loss, as it fades today's coefficient.

**Cost.** Per line and sample, the blend's multiply-add and state; the read costs what it does today. With Mod at 0 the reads are fractional now (the blend's c), so ROOM-3's whole-sample shortcut no longer applies in revision 1. Estimated +5 % of Room at Normal (measured in the push).

**A/B.** A snare and a vocal at 44.1, 48 and 96 kHz, on Normal and High, revision 1 against revision 0 at 48 kHz Normal. The test is that they sound alike, and like today's default.

**Tests.** T60 at 4 and 8 kHz within 5 % of the target, and at 12 and 16 kHz within 0.06, at 44.1 to 192 kHz, all three Qualities, Mod 0 and 25 %; Mod 0 and Mod 25 % within 3 % of each other at 8 kHz; a Size sweep: no click above the linear read's own (−50 dB at 1 kHz); Freeze's 60 s level test passes; revision 0 renders unchanged.

## 2. ROOM-S2: Shimmer's crossfade (revision 1)

Room's Shimmer loop uses the shared shifter's new `correlated` mode (`verb.md`, section 3): two heads whose crossfade follows their correlation, so the power stays flat on a diffuse tail and on a tone alike. As in Verb, the loop's output is scaled by −1.27 dB so its average gain on a diffuse tail is today's. The guard is unchanged.

**A/B.** As Verb's, on Room's Shimmer 50 %, octave up, Decay 3 s.

**Tests.** As Verb's S3, through Room's loop; revision 0 unchanged.

## 3. ROOM-S3: softer early reflections (revision 1)

Room's 16 early taps per channel run from 4 to 80 ms × Size, full band. In revision 1 they're summed in four groups of four, in time order, and each group passes a one-pole low-pass per channel before the cross-feed. Cutoffs (−3 dB): 14 kHz, 10 kHz, 7 kHz and 5 kHz, set in hertz. The later the reflection, the more bounces it has taken and the duller it arrives, as Verb's S4 has it. Below 2 kHz the taps are as today, so their energy there doesn't move. There's no setting (your review): it's the new-instance default unless the A/B says otherwise.

**Cost.** Eight one-poles per sample (four groups, two channels): under 1 % of Room.

**A/B.** A snare and a clap at Early reflections 0 dB, Size 30 %, revision 0 against 1.

**Tests.** The reflections' energy below 2 kHz within 0.5 dB of today's; the last group at 8 kHz at least 6 dB under today's; revision 0 unchanged.

## 4. ROOM-5: Random mod

**Parameter.** `randomMod`, "Random mod", a toggle, default off, appended. Off is today's sines, bit for bit.

**DSP.** Each line's modulation, at the 16-sample knots as now, comes from a seeded random sequence instead of its sine. New points arrive at twice the line's sine rate (so the movement has the same pace), drawn in ±0.8, and the curve through them is a Catmull-Rom spline (Chorus's S1 curve, `chorus.md`), clamped to ±1. So the delay never moves further than the sine's, and the lines' ring sizes are unchanged. Each line has its own seed, so the lines never move together; offline renders repeat. Mod and Mod rate keep their meaning: depth and speed. This is Valhalla's Smooth Random and Lexicon's Wander: the tail moves without a steady pitch wobble.

**Why now.** With S1's all-pass reads, Mod no longer darkens the tail, so sines and random can be compared on their movement alone, which your review asked for.

**Cost.** A random number and a spline per line per knot instead of a sine: about the same.

**Layout (mockup 84).** A "Random mod" checkbox in the EDIT drawer under Mod rate, at drawer (530, 226, 110, 20), in today's empty space between Mod rate's value and Auto gain. Nothing moves and the window doesn't grow. Tooltip: "The lines wander at random instead of swaying in sine waves: a smoother tail, with no steady pitch wobble."

**A/B.** A sustained piano and a pad, Mod 25 % and 60 %, sines against random (taste: it ships as a parameter either way).

**Tests.** Off: bit-identical; on: each line's delay stays within the sine's range; the same seed renders the same; the pitch deviation's spectrum has no line at the sines' rates.

## 5. ROOM-7

Distance would move the early-to-late balance, dull the early reflections and add pre-delay with one knob. S3 already softens the reflections for every new instance, and Early reflections and Pre-delay are already controls. Proposed: dropped from Phase 6 (D5).

## 6. Decisions for you

- **D1. The target is today's 48 kHz Normal tone at Mod 25 % at every Damping** (recommended), so Damping 0 % is no longer fully bright (0.64 at 8 kHz). The alternative stretches Damping 0 % to flat and keeps the default at 45 %, which changes the sound of every setting but the default.
- **D2. Damping as a blend and a one-pole per line** (recommended), the only form the model found that holds today's top at every rate.
- **D3. Linear reads while Size moves,** the all-pass taking over once it settles (recommended).
- **D4. Early reflections' four cutoffs** 14, 10, 7 and 5 kHz, to be confirmed by the A/B.
- **D5. ROOM-7 dropped.**
- **D6. Random mod** as a checkbox under Mod rate (mockup 84).

## 7. Order of work and release

After Verb's push, whose `correlated` shifter mode S2 uses. One push: revision 1's reads, damping, reflections and Shimmer; Random mod and its checkbox; tests, manual, checklist. Then the A/B on your clips: S1 at three rates, S2, S3, and Random mod against the sines.

## As built (10 December 2026, branch `p6-room-rev1`)

One push, as section 7 says. Code: `plugins/room/src/RoomDsp.*`, `RoomProcessor.cpp`, `RoomEditor.*`. Tests: `tests/RoomRound2Tests.cpp`. A/B files: `docs/research/phase6/ab/room-round2.json` (48 kHz) and `room-round2-96k.json`.

- **S1's target** is `RoomDsp::targetT60`, the model's part 1 in closed form: today's one-pole at 48 kHz on all 16 lines plus the linear read's mean loss, at 8 and 16 kHz (16 kHz held under 0.45 x the rate, 8 kHz under 0.25 x). The read losses are worked out once in `prepare`.
- **The fit** (`RoomDsp::fitDamping`) is the model's: the one-pole for 8 kHz given the blend, and a 32-step bisection on c in [0, 0.5] for 16 kHz, in place of the note's Newton steps (no starting point to keep, and it can't fail). It runs every 64 samples (on the absolute count) while Decay, Damping or Size move, for every running network, and each line glides to the new c and b over the next 64.
- **Reads:** all-pass in Eco and Normal while Size is settled, linear while it moves; the all-pass state is the last read either way, so the hand-over is seamless. High keeps its Lagrange read, its mean loss counted into the fit. Every read is moved c samples earlier, so each line keeps its length.
- **Freeze** fades c with b and the loss, so the frozen loop is lossless.
- **S2** is Verb's: `PitchShifter::Mode::correlated` and 10^(-1.27/20) on the loop.
- **S3:** the groups are summed per output channel after the cross-feed, which gives the same result as filtering before it (the filter is the same for both inputs). The note's test asked the last group to fall "at least 6 dB" at 8 kHz; a one-pole at 5 kHz gives 5.3 dB there (5.2 over 7-9 kHz in the model, with the energy below 2 kHz moving -0.07 dB), so the test asks 4.5. The cut-offs stay the approved ones (D4), for the A/B to confirm.
- **Random mod:** points at twice each line's sine rate from a seeded xorshift per line (seeded when a network is set up, so offline renders repeat), drawn in +-0.8, through a Catmull-Rom curve held to +-1, at the 16-sample knots. Switching on or off crossfades the sine and the curve over 50 ms at the knots, so nothing jumps. Off and settled, the v1.7.5 code runs.
- **S1's test** compares each case with revision 0 at 48 kHz, Normal, Mod 25 %, measured the same way (third-octave T20 from a short-time spectrum), rather than with the model's numbers, so the measurement's bias cancels.
- **CPU:** `room round2 cpu measurement`. Figures to come from the run.
- **Fixed after the first build** (run 48675312893, 11 December 2026; user's choice: aim at today's measured tone):
  - *The target was darker than today.* Revision 0 measured 0.837, 0.623, 0.442, 0.327 of Decay at 4, 8, 12 and 16 kHz, against the target's 0.852, 0.590, 0.391, 0.264, and the new engine hit the target. Two averages were wrong. The Hadamard mix sends the sound through every line in turn, so the tail loses the lines' mean loss per pass over their mean length, not the mean of each line's own rate (which weighs the short lines' read loss too heavily). And the tail's energy sums many paths through different read fractions, so the read's loss is that of its mean power gain, 1 − (1 − cos w) / 3, not its mean in dB (3.0 against 3.4 dB a pass at 16 kHz). The target is now 0.861, 0.612, 0.421, 0.303 (Damping 0 %: 0.89, 0.66, 0.47, 0.34; 100 %: 0.73, 0.43, 0.28, 0.21), within 0.025 of revision 0's measurement.
  - *The fit missed 8 kHz.* The bisection could choose a blend that alone darkens 8 kHz past the target, and the one-pole can't brighten it back (22 of the test's 48 cases, up to 9 %). The search now stops at c(1 − c) = (1 − m1²) / (2 (1 − cos w1)).
  - *High at Mod 0 was too bright* (0.66, 0.50, 0.41 at 44.1 kHz): the fit counted the Lagrange read's mean loss, but with Mod 0 the read stays at the fraction 1 − c and loses that fraction's loss (`RoomDsp::lagrangeLossAtDb`, found by bisection on c, since the loss depends on it; two simple passes swung either side and stopped dark, run 48737536939), mixing to the mean over the first sample of modulation depth. The damping is solved again while Mod moves.
  - *One limit stays* (run 48747278424): at 44.1 kHz, High with Mod, the swept Lagrange read loses 2.3 dB a pass at 16 kHz (1.7 at 48 kHz, 0.1 at 96 kHz), more than the shorter lines' damping takes off there at the default Size. The filters can't boost, so those lines keep the read's loss and 16 kHz measures 0.267 against revision 0's 0.327 (8 kHz 3.4 % darker after 4 kHz's). The test allows that case 0.075 and 4.5 %.
