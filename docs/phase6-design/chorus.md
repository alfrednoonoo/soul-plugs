# Phase 6 design note: Soul Chorus

**Status: approved (user, 8 December 2026): every recommendation, the layouts and the proposed drops** (`README.md`). No code before it's approved.

This note covers everything approved for Chorus that still needs a design:

| Item | What | Kind | How it reaches you |
|---|---|---|---|
| CHORUS-S1 | Smooth random that keeps moving (Catmull-Rom) | sound fix | revision 2 |
| CHORUS-S4 | A Vocal double preset that doubles | preset values | the factory preset |
| CHORUS-S2 | Age gentler at low settings | taste | revision 2, if the A/B prefers it |
| CHORUS-S3 | An even Flange sweep | taste | revision 2, if the A/B prefers it |
| CHORUS-S5 | Spread 100 % by default | taste, parameter default | new instances, if the A/B prefers it |

The review: `research/phase6/sound/chorus.md`. Model: `chorus-model.py`, beside this note. Chorus has no step 6 items. Round 2 lowered step 5's CHORUS-4 (clock-tied BBD filter) and CHORUS-5 (Age's aliasing), which stay where they are (section 6). Nothing here adds a control, so there's no mockup.

Chorus is at DSP revision 1 (v1.7.5: CHORUS-3). S1, and S2 and S3 if their A/Bs prefer them, make **revision 2**. Revisions 0 and 1 keep their code, and their legacy render tests prove it.

## 1. CHORUS-S1: smooth random that keeps moving (revision 2)

Today's smooth random LFO (Doubler always, and Classic or Ensemble's Smooth random shape) runs a smoothstep between hashed points. Its slope, the pitch, is zero at every point, so the pitch stops once a cycle and the wobble has a beat. In revision 2 the curve between points p1 and p2 is a Catmull-Rom spline through p0 to p3, the same hashed points one cycle either side. The hash is unchanged.

Model (part 1), 20 000 random points:

| | curve rms | pitch rms | \|pitch\| at the points / rms | share of \|pitch\| that repeats every cycle | peak |
|---|---|---|---|---|---|
| Today: smoothstep, points ±1 | 0.500 | 0.893 | 0.07 | 24.9 % | 1.000 |
| Catmull-Rom, points ±1 | 0.524 | 0.880 | 0.40 | 12.1 % | 1.21 (worst 1.25) |
| Catmull-Rom, points ±0.8 | 0.419 | 0.704 | 0.40 | 12.1 % | 0.97 |

**Overshoot.** With points in ±1 the spline can reach ±1.25. Round 2 proposed scaling the points back to ±0.8, but that takes 21 % off the pitch at every setting. Instead the points stay at ±1, so the wobble is today's size, and only the sweep's limit takes the overshoot: the cap `0.95 × centre` becomes `0.95 × centre / 1.25` for the smooth random curves. So the cap binds sooner, which matters only at short Delays with deep Depth: below Delay 6.6 ms at Depth 100 %, against 5.3 ms today. The delay line already has room: 30 ms + 1.32 × 5 ms (Ensemble's 7 % sine on top) is inside its 37.35 ms.

**Cost.** Four hashes per evaluation instead of two, every 8 samples: estimate +0.01x Comp at 6 voices.

**A/B.** A lead vocal and a sustained synth pad in Doubler (Rate 0.8 Hz, Depth 45 %), and Classic with the Smooth random shape.

**Tests.** \|pitch\| at the points over 0.3 × rms; the repeating share under 15 %; the sweep never past 95 % of the delay at any Delay and Depth; revisions 0 and 1 render unchanged.

## 2. CHORUS-S4: the Vocal double preset

Today it's Doubler at the defaults: Delay 7 ms, Depth 45 %. That's a chorus, not a double, which wants a separate voice 15 to 30 ms late with little wobble. The preset gets **Delay 20 ms, Depth 30 %** (D1), with the A/B picking from 15, 20 and 25 ms. It's a factory preset change only: saved projects and user presets don't move, and the DSP is untouched.

**Test.** The preset loads its values.

## 3. CHORUS-S2: Age gentler at low settings (revision 2, taste)

Age's drive goes from `1 + 3 × Age` to `1 + 3 × Age²`. Age 100 % stays at 4, and the filter and hiss are unchanged. Model (part 2), THD of a tone through the curve at −12 / −6 dBFS:

| Age | today | new |
|---|---|---|
| 10 % | 0.87 / 3.20 % | 0.55 / 2.08 % |
| 25 % (default) | 1.54 / 5.40 % | 0.73 / 2.71 % |
| 50 % | 2.99 / 9.51 % | 1.54 / 5.40 % |
| 80 % | 5.16 / 14.41 % | 3.96 / 11.84 % |
| 100 % | 6.76 / 17.39 % | the same |

**A correction to round 2's test.** It asked for the wet's THD at −12 dBFS to be under 0.2 % at Age 25 %. Through round 2's own wet path (three voices, Low cut) the new curve gives 0.25 to 0.51 % from 200 Hz to 3 kHz, half of today's 0.53 to 1.08 %. Even drive 1.0 would give about 0.26 % at 200 Hz, because the curve distorts at that level whatever the drive. So the test becomes: THD at Age 25 % at most half of today's at 200 Hz to 3 kHz, and Age 100 % unchanged.

**A/B.** A mix bus and a clean electric guitar at −6 dBFS peaks, Age 25 %, today's curve against the new.

## 4. CHORUS-S3: an even Flange sweep (revision 2, taste)

Today Flange sweeps the delay as a sine between 0.05 and 1.95 × the centre, so the first notch, at 1/(2 delay), lingers low and rushes through the top. Revision 2 sweeps linearly in log delay between the same two limits. It's an `exp2` per voice and channel every 8 samples. Model (part 3), share of time per octave of the notch's travel, Depth 100 %:

| Delay | today | even sweep |
|---|---|---|
| 7 ms (115 Hz to 4.5 kHz) | 21, 33, 16, 11, 8, 8, 3 % | 11, 20, 13, 12, 13, 21, 10 % |
| 3 ms (275 Hz to 10.7 kHz) | 48, 18, 12, 8, 8, 6 % | 27, 14, 12, 13, 17, 18 % |
| 15 ms (52 Hz to 2.0 kHz) | 28, 28, 15, 10, 8, 10 % | 15, 18, 13, 12, 14, 29 % |

**The catch.** With the same limits the sweep's mean delay falls to 0.64 × the centre (7 ms: 2.23 → 1.42 ms), so the flange sits brighter on average. Keeping the mean would need a longer top limit, past 10 ms, which would make it a different effect. The A/B decides (D3).

**A/B.** A drum loop and white noise on the Slow flange preset (Rate 0.2 Hz, Feedback +60 %) at Depth 100 %.

**Tests.** At Delay 7 ms each octave of the notch's travel gets 10 to 25 % of the time; the limits are today's; revisions 0 and 1 unchanged.

## 5. CHORUS-S5: Spread 100 % by default (taste)

At Spread 60 % the voices' LFOs don't cancel, so a mono sum still wobbles at about half of one voice's depth. At 100 % they're spread round the whole cycle and the common wobble is gone (model, part 4):

| Voices | Spread 60 % | Spread 100 % |
|---|---|---|
| 2 | 59 % | 0 % |
| 3 (default) | 54 % | 0 % |
| 4 to 6 | 51-52 % | 0 % |

Ensemble's 6.7 × sine doesn't cancel the same way (at 3 voices 17 % against 20 %; at 4 voices 27 % against 95 %), but it's 7 % deep, so the main sine dominates.

If the A/B prefers it, the parameter's default becomes 100 %. Saved projects and user presets keep their stored Spread. Factory presets that don't set Spread (all eight today) would move to 100 % with it. The proposal is that they do, since the presets are meant to show the default sound (D4). It isn't a DSP revision: every saved state already holds Spread, which Chorus has had since v1.7.0.

**A/B.** A vocal summed to mono, Ensemble with 3 voices, Spread 60 % against 100 %.

**Test.** The voices' mean LFO is flat at 100 % for 2 to 6 voices, Classic.

## 6. Round 1's step 5 items

- **CHORUS-4** (clock-tied BBD filter) is kept only if the S2 A/B finds a long-Delay Age setting (20-30 ms) too bright. No design until then.
- **CHORUS-5** (Age's aliasing): High cut takes the wet down before the curve and Age's low-pass follows it. With S2 the drive at the default falls further. Proposed: measured once in the S2 push (Age 100 %, a −6 dBFS 5 kHz tone) and closed if under −80 dBFS.

## 7. Decisions for you

- **D1. Vocal double: Delay 20 ms, Depth 30 %,** the A/B choosing among 15, 20 and 25 ms.
- **D2. S1's overshoot taken by the sweep's cap,** with the points left at ±1 (recommended), rather than scaled to ±0.8, which shrinks the wobble by 21 %.
- **D3. S3's even sweep between today's limits,** accepting the brighter mean (if the A/B prefers it).
- **D4. Factory presets follow S5's new Spread default** (recommended).
- **D5. S2's test set to "half of today's"** in place of round 2's 0.2 %, which no drive can meet.

## 8. Order of work and release

One push: revision 2 (S1, and S2 and S3 behind a build switch until their A/Bs), the Vocal double values, the Spread default, tests, manual and checklist. Then the A/Bs on your clips. Whichever taste items lose are taken out of revision 2 before the release.

## As built (10 December 2026, branch `p6-chorus-rev`)

One push, as section 8 says. Code: `plugins/chorus/src/ChorusDsp.*`, `ChorusProcessor.*`. Tests: `tests/ChorusRound2Tests.cpp`. A/B file: `docs/research/phase6/ab/chorus-round2.json` (`"old": 1`).

- **S1:** `ChorusDsp::lfoValue (shape, phase, seed, catmull)`; the voices' LFOs take it from revision 2. The cap, 0.95 x centre / 1.25, applies wherever the curve is smooth random (Doubler, and any mode on the Smooth random shape, Flange included), through `sweepMs (..., catmullCurve)`. The editor's screenshot preview still draws revision 0's curve (it's a still picture).
- **S2 and S3** are in revision 2 behind `ageSquaredInRevision2` and `evenFlangeInRevision2` (both on) in `ChorusDsp.h`; a losing A/B turns its switch off before the release. S3 warps the LFO at each 8-sample segment's ends to the straight-line value that lands on the log-delay sweep, so it costs one `exp2` per voice and channel every 8 samples, as the note says.
- **S3's test** judges the octaves the notch crosses whole, on power-of-two edges as the model's histogram: 12 to 21 % each (scratch model with the plugin's limits; today 8 to 33 %). The note's "each octave 10 to 25 %" also counted the two partial octaves at the ends.
- **S5:** Spread's parameter default is 100 %. `ChorusProcessor::valueForMissingParameter` gives 60 % to a state or user preset without Spread (none should exist: Spread came with Chorus in v1.7.0), so nothing saved moves. Factory presets use the parameter's default, so they follow it (D4).
- **CHORUS-5** is measured in `Chorus round 2 CHORUS-5` (Age 100 %, -6 dBFS 5 kHz). The figure goes here from the run.
- **CPU:** `chorus p6 cpu measurement` now times the latest revision. Figures to come from the run.
