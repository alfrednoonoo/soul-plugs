# Phase 6 design note: Soul MultiComp

**Status: approved (user, 8 December 2026): every recommendation, the layouts and the proposed drops** (`README.md`). No code before it's approved.

This note covers everything approved for MultiComp that still needs a design:

| Item | What | Kind | How it reaches you |
|---|---|---|---|
| MULTICOMP-S1 | Each band holds through its own lowest cycle | sound fix | revision 2 |
| MULTICOMP-S2 | Linear phase: the transition scales with the crossover | sound fix | designed in `core.md` (step 4) |
| MULTICOMP-S3 | Dynamic phase as the default for new instances | taste, default | the Crossover default, after its CPU measurement |
| MULTICOMP-S4 | Feedback reaches the ratio shown | sound fix | revision 2, with `comp.md` S1 |
| MULTICOMP-S5 | Default times that follow the band | taste, defaults | new instances |
| MULTICOMP-S6 | Crest per band | parameter, layout | appended, default Off |
| MULTICOMP-S7 | Adaptive thresholds | parameter, layout | appended, default 0 % |
| MULTICOMP-S8 | Optical per band | parameter, layout | appended, default Normal |
| MULTICOMP-10 | Ripple-free detector (round 1, step 6) | parameter | proposed dropped: S1 does it (D7) |
| MULTICOMP-12 | Oversampling (round 1, step 6) | parameter | proposed dropped (D7) |

The reviews: `research/phase6/sound/multicomp.md` and `research/phase6/multicomp.md`. Model: `multicomp-model.py`, beside this note; it reuses round 2's band path. Mockup: `reference/phase6/88__multicomp_p6_band_page_mockup.png`, drawn by `design/phase6-mockup-src/multicomp_band_page_mockup.py`.

MultiComp is at DSP revision 1 (v1.7.5: MULTICOMP-9). S1 and S4 make **revision 2**. Revisions 0 and 1 keep their code, and their legacy render tests prove it. Step 4's linear-phase rewrite (`core.md`, with MULTICOMP-6 to 8 and S2) is separate and keeps its own place in the order.

## 1. MULTICOMP-S1: a hold per band (revision 2)

A band's follower ripples at twice the frequency of the lowest notes in it: release starts on every half cycle. In revision 2 each band's follower holds for half the period of its lower crossover before it releases, using `Compression.h`'s hold option, which `comp.md` S2 adds (off for every old path). Band 1 has no lower crossover, so it uses 31 Hz. The hold is recomputed only when a crossover moves.

Model (part 1), the holds:

| Layout | Holds |
|---|---|
| 4 bands, default crossovers | 16.1, 4.2, 0.4, 0.1 ms |
| 8 bands | 16.1, 8.3, 4.2, 2.0, 1.0, 0.5, 0.2, 0.1 ms |

And THD of a sine 12 dB over threshold (2:1, Attack 10 ms, Release 120 ms, RMS 5 ms), in dB:

| | Auto release | Auto + hold | Plain release | Plain + hold |
|---|---|---|---|---|
| Band 1, 40 Hz | −46.8 | −124.6 | −54.4 | −124.6 |
| Band 1, 80 Hz | −58.5 | −135.5 | −66.2 | −135.5 |
| Band 2, 150 Hz | −69.3 | −145.7 | −77.1 | −145.7 |
| Band 2, 250 Hz | −78.1 | −153.5 | −85.9 | −153.5 |

The review left open whether plain release gets the hold too. The model shows it helps just as much, so it does (D1). The cost is a release that starts up to 16 ms later on band 1 and under 5 ms above it. Round 2 measured that on a drum hit: it's under a decibel 50 ms after the hit.

**Tests.** 40, 50 and 80 Hz sines 12 dB over band 1's threshold: THD under −100 dB; the Multiband Limiter preset under −100 dB (−23 dB today); band 4's release within 0.1 ms of today's; revisions 0 and 1 unchanged.

## 2. MULTICOMP-S2

Designed in `core.md` with the step 4 rewrite of `LinearCrossover`: each low-pass gets the Kaiser length for a transition of half its crossover, capped at 4095 taps and centred at today's latency. Nothing more here.

## 3. MULTICOMP-S3: Dynamic phase as the default

Dynamic phase is the Crossover choice that leaves the signal untouched until a band acts. LR 24 delays the bass by 4.4 to 5 ms even when idle. The proposal makes it the parameter's default, so new instances and the Default preset use it, and saved projects keep their stored choice. The Master Linear preset sets Linear phase and stays as it is; the other presets, which don't set Crossover, follow the default.

**First, the CPU.** Its cost was never recorded. The push measures Dynamic phase against LR 24 at 4 and 8 bands (§0.4: five runs, the median, against Comp). If it's over 1.5 × LR 24 at 4 bands, the default stays LR 24 and the result is reported (D2).

**Manual.** One line on when each crossover suits: LR 24 for the lowest CPU, Dynamic phase for no phase change while idle, Linear phase for mastering, at a latency.

**A/B.** A drum bus and a mix, idle and with 3 dB of reduction on band 1, LR 24 against Dynamic phase.

## 4. MULTICOMP-S4: feedback reaches the ratio shown (revision 2)

`comp.md` S1 keeps the feedback loop as it is and adds a feed-forward term: the reduction target becomes the reduction of the output level at slope S plus the reduction of the input level at slope S², with S = 1 − 1/R. That settles at exactly R:1 with today's loop timing. MultiComp's band takes the same option from `Compression.h`. In Feedback detect the band's input term reads the band's own input through the band's detector EQ and RMS, and Range and Upward follow `comp.md`. This is a second detector path per band, only for bands in Feedback detect.

**A/B.** As `comp.md` S1, on a drum bus with bands 1 and 3 in Feedback at 4:1.

**Tests.** The static ratio within 2 % of the knob from 1.5:1 to 20:1 per band in feedback; feedback and feed-forward give the same steady output within 0.1 dB.

## 5. MULTICOMP-S5: default times that follow the band

Every band defaults to Attack 10 ms and Release 120 ms. The new defaults, as LinMB's and common practice:

| Band | Attack | Release |
|---|---|---|
| 1 | 20 ms | 200 ms |
| 2 | 10 ms (as today) | 120 ms (as today) |
| 3 | 5 ms | 100 ms |
| 4 to 8 | 2 ms | 60 ms |

They're parameter defaults (`b<n>att`, `b<n>rel`), so saved projects and user presets keep their stored times. Every factory preset but Default sets its own times and is unchanged. Default (thresholds at 0 dB) only shows them once a threshold is lowered. When "+" adds a band it takes that band's default times, as today.

**A/B.** A mix at −20 dB thresholds, 2:1, equal times against these.

## 6. MULTICOMP-S6 to S8: Crest, Adaptive and Optical per band

**Parameters**, per band, appended:
- `b<n>crest` ("Crest"), 0 to 24 dB, Off at the top, default Off;
- `b<n>adapt` ("Adaptive"), 0 to 100 %, default 0;
- `b<n>opto` ("Detector"), a choice of Normal and Optical, default Normal.

Off, 0 and Normal are today's sound, bit for bit.

**Crest (S6).** The band's detector hears `max(RMS level, peak level − Crest)`. The peak follower rises instantly and falls over 30 ms. So the band also reacts to a hit that stands Crest dB above its RMS, as MD3's Crest does. It matters when RMS size is longer than the hits. Model (part 2), RMS size 30 ms, a 2 ms click 18 dB over a steady tone, 2:1:

| Crest | Reduction on the clicks | Reduction on the tone between |
|---|---|---|
| Off | 0.7 dB | 0.3 dB |
| 6 dB | 2.0 dB | 0.6 dB |
| 12 dB | 0.9 dB | 0.4 dB |

At today's 5 ms RMS size the RMS already catches most hits, and Crest adds little. Cost: one one-pole and an `abs` per band with Crest on.

**Adaptive (S7).** A band's threshold rises by Adaptive × the band below's overshoot (its detector level over its own threshold, in dB), capped at +12 dB. So when the bass is loud and compressing, the bands above it compress less: the de-masking LinMB's Adaptive does. Band 1 has no band below, so its knob is disabled. Model (part 3), band 1 9 dB over, band 2 steady 6 dB over at 2:1: band 2 reduces 3.0 dB at Adaptive 0, 0.8 dB at 50 % and none at 100 %. With band 1 quiet it's 3.0 dB at every setting. Cost: one multiply-add per band.

**Optical (S8).** The band's target goes through Comp's `OpticalFollower` (shared in `Compression.h`), as Comp's Optical style does. Cost: about Comp's Optical cost per band that uses it.

**Layout (mockup 88).** The band panel has no free space, and the drawer's free space is too small for three controls. So the EDIT drawer gets two pages, switched at drawer (90, 12, 150, 22) beside the EDIT title:
- **General**: today's drawer without its detector EQ section (Attack = 90 % rise, Log-scale, Output, Set all bands, the crossover slopes).
- **Band 2** (it follows the selected band tab, as the detector EQ does today): Detector (Normal or Optical), a dropdown at (110, 60, 130, 24) with its label at (24, 60); Crest at (300, 40, 70, 99); Adaptive at (380, 40, 70, 99), in the band's colour; and the detector EQ section, moved from General to the same place it has now.

Nothing on the main page moves and the window doesn't grow. The drawer opens on General.

Tooltips:
- Crest: "The band also reacts to hits this many dB above its average level. Off listens to the average only. Matters most with a long RMS size."
- Adaptive: "Raises this band's threshold while the band below is compressing, so a loud bass doesn't pull down the bands above it."
- Detector: "Optical: a slower, smoother release that eases off the longer the band has been compressing, like Soul Comp's Optical."

**A/Bs.** S6: a drum bus, 2-4 dB of reduction, RMS size 30 ms, Crest 12 dB against Off. S7: a full mix with a loud bass line, bands 2 and 3 compressing, Adaptive 100 % against 0. S8: a vocal and a mix bus, 3-6 dB of reduction, Normal against Optical.

**Tests.** Off, 0 and Normal are bit-identical; Crest: a click's reduction rises as Crest falls; Adaptive: band 2's reduction as in part 3 within 0.2 dB; band 1's Adaptive has no effect; Optical matches Comp's Optical follower on the same detector signal.

## 7. MULTICOMP-10 and 12

- **MULTICOMP-10** (a Hilbert detector for low bands) was for bass ripple. S1 removes it (THD under −120 dB) for no CPU and no parameter. Proposed: dropped (D7).
- **MULTICOMP-12** (2x and 4x oversampling): aliasing is already measured at −140 dB relative at 5 and 10 kHz (`docs/research/bench-2026-11-17.md`), and the cost would be 2 to 4 × the band loop. Proposed: dropped (D7).

## 8. Decisions for you

- **D1. S1's hold for plain release too,** not only Auto (recommended: the model shows the same gain).
- **D2. Dynamic phase as the default only if its CPU is under 1.5 × LR 24** at 4 bands, and the A/B agrees.
- **D3. S5's times** as in section 5; factory presets keep theirs.
- **D4. Crest's range 0 to 24 dB with Off at the top.**
- **D5. Adaptive driven by the band below's overshoot,** capped at +12 dB.
- **D6. The drawer split into General and Band pages** (mockup 88), the detector EQ moving to the Band page.
- **D7. MULTICOMP-10 and 12 dropped.**

## 9. Order of work and release

After Comp's push, which adds the hold and the feed-forward term to `Compression.h`. One push: revision 2 (S1 and S4), S5's defaults, S6 to S8 and the drawer pages, tests, manual and checklist, with S3's CPU measured in the same run. S3's default then waits for that number. Then the A/Bs on your clips.

## As built (11 December 2026, branch `p6-multicomp-rev`)

One push, as section 9 says. Code: `plugins/multicomp/src/MultiCompDsp.*`, `MultiCompProcessor.*`, `MultiCompEditor.*`, `fancy-core` `ViewTabs::setNames`. Tests: `tests/MultiCompRound2Tests.cpp`. A/B file: `docs/research/phase6/ab/multicomp-round2.json` (`"old": 2`; S5, Crest, Adaptive and Optical are settings, judged in REAPER).

- **Revision 3, not 2.** Step 4's linear-phase rewrite took revision 2, so S1 and S4 are revision 3. Revisions 0 to 2 keep their code; the legacy and P6 tests cover them.
- **S1:** the hold is set when a crossover moves, from the sanitised crossovers; Auto release and plain release both get it (D1). The Optical follower gets the same hold.
- **S4:** the input term reads the band's audio where it's compressed (after the lookahead ring, where the output the loop hears is), through a second set of the detector EQ's filters and a second RMS. Expanders (Ratio under 1:1) leave it out: their loop is as it was. With Upward on, the lift is Comp's blend (output term at the up slope, input term at its square, Max lift caps the sum, the Floor reads the input).
- **S6:** the note's figures assumed another attack. At Attack 1 ms, Release 100 ms and the note's click, a scratch model of the code gives 3.3 dB on the click with Crest Off, 4.2 at 12 dB and 7.2 at 6 dB. The test checks that order, as the note's test line says.
- **S7:** model, band 1 at -21 dB RMS through a 600 Hz crossover: band 2 reduces 3.0, 0.83 and 0 dB at 0, 50 and 100 %.
- **S8:** within 0.25 dB of a stand-alone `OpticalFollower` given the same step at 0.05, 0.1 and 0.3 s (scratch model). Normal and Optical cross near 0.3 s, so the test checks their difference at 0.05 and 0.1 s only.
- **Layout:** as mockup 88. The drawer opens on General; the Band page hides the slopes, and General hides the band's controls. Screenshot `multicomp-band-page`.
- **S3:** `multicomp round 2 cpu measurement` prints Dynamic phase against LR 24 at 4 and 8 bands, and round 2's own costs. The default stays LR 24 until the figures are in (D2). Figures to come from the run.
- **S3, the default** (16 December 2026, user; branch `p6-comp-presets-dynamic-default`): Dynamic phase costs 1.19 x LR 24 at 4 bands and 1.17 x at 8 (run 48982734465, Windows), under D2's 1.5 x, so `crossover`'s default is Dynamic phase. A saved project or user preset keeps its stored choice, and a state without one reads LR 24 (`valueForMissingParameter`; test in `tests/MultiCompW2bTests.cpp`). The drawer's screenshot and the slope menu's pick LR 24, since the slopes are dimmed in Dynamic phase. The A/B is tests 47 to 50 (`docs/research/phase6/ab/multicomp-default-crossover.json`); if LR 24 is preferred there, the default goes back.
- **S2's A/B** (16 December 2026): tests 45 (MultiComp) and 46 (DS), from `multicomp-step4.json` and `ds-step4.json`. Each file is run at `"old": 1` and `"old": 2` and the two `old.wav` compared, so only step 4's filters differ. Idle, they match to -122 dB or better. Compressing, the worst 400 ms window is -39.1 dB (MultiComp, the mix) and -18.0 dB (DS, the break).
