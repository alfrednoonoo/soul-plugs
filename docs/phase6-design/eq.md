# Phase 6 design note: Soul EQ

**Status: approved (user, 8 December 2026): every recommendation, the layouts and the proposed drops** (`README.md`). No code before it's approved.

This note covers everything approved for EQ that still needs a design:

| Item | What | Kind | How it reaches you |
|---|---|---|---|
| EQ-S1 | Character adds only what the curve changes | sound fix | revision 1 |
| EQ-S2 | Dynamic bands hold through their lowest cycle | sound fix | revision 1 |
| EQ-S3 | Auto gain matches loudness (K-weighted) | sound fix | revision 1 |
| EQ-S4 | Spectral levels over 1/6 octave | sound fix | revision 1, if the A/B agrees |
| EQ-S5 | A proportional bell | parameter, layout | appended, default Constant |
| EQ-S6 | A frequency-dependent Subtle | sound change | a later revision, after S1 is heard |
| EQ-S7 | An "Air 40k" factory preset | preset | added |
| EQ-6 | Longer linear-phase lengths, a lighter window | two choices, and a window | appended choices; the window in revision 1 |
| EQ-10 | Non-uniform partitions for the long lengths | efficiency | with EQ-6, if measured to be needed |
| EQ-7 | Natural Phase | parameter | proposed dropped (D8) |

The reviews: `research/phase6/sound/eq.md` and `research/phase6/eq.md`. Model: `eq-model.py`, beside this note, for S5 and EQ-6; round 2's model (`sound/eq-sound-model.py`) has the figures quoted for S1 to S4 and S7. Mockup: `reference/phase6/94__eq_p6_bell_shape_mockup.png`, drawn by `design/phase6-mockup-src/eq_bell_shape_mockup.py`.

EQ has no DSP revision yet: step 3's items (EQ-1 to 4, 11) were all bit-exact. S1 to S4 and EQ-6's window make **revision 1**. Revision 0 keeps today's code, and a legacy render test proves it. EQ-5 (linear phase on our FFT) is in `core.md`, and the long lengths here use that engine. Clean, the default Character, and static bands aren't touched by S1, S2 or S6.

## 1. EQ-S1: Character adds only what the curve changes (revision 1)

**Today** Subtle and Warm run first-order ADAA on the whole signal at the base rate (`EqDsp.cpp:1210-1222`). Below the curve's knee, ADAA's output is just the mean of two neighbouring samples, a low-pass of cos(ω/2): −2.0 dB at 10 kHz, −6.0 dB at 16 kHz and −11.7 dB at 20 kHz at 48 kHz, worse at 44.1. Linear phase has the same loss, and 2x still loses 2 dB at 20 kHz.

**The design.** As Soul Comp's `CharacterStage::process` (`CompDsp.cpp:113-135`), without its emphasis:

`y = x + (ADAA_curve (x) − ADAA_line (x))`,

where `ADAA_line` is what ADAA gives for a straight line, the two-sample mean. Their difference holds only the curve's bend, so the dry signal passes untouched and only the added harmonics carry ADAA's half-sample average, where it does its job against aliasing. Warm's DC blocker moves onto the added part. Oversampling and Linear phase work as now; the stage stays where it is.

From round 2's model: flat to 0.00 dB at 20 kHz at every rate; THD, H2 and H3 at 1 kHz within 0.1 dB of `docs/eq.md`'s table (Subtle 0.025 / 0.098 / 0.385 %, Warm 0.108 / 0.425 / 1.60 %).

**CPU.** One add and one multiply per sample and channel.

**A/B.** A full mix and a vocal with air, Subtle and Warm at Oversampling Off, revision 0 against 1, matched in loudness. Revision 0 will sound darker; if that darkness is preferred, it belongs in a band, not in the Character stage.

**Tests.** A −40 dBFS sweep through Subtle and Warm at 44.1 and 48 kHz within 0.05 dB to 20 kHz; THD, H2, H3 at −18, −12, −6 dBFS within 0.1 dB of today's; Warm's DC under −80 dBFS on a full-scale asymmetric input; a 20 Hz sine through Warm within 0.02 dB; Clean bit-exact.

## 2. EQ-S2: dynamic bands hold through their lowest cycle (revision 1)

**Today** the detector's 5 ms mean square (`EqDsp.cpp:30`, `:368`) ripples at twice a bass note's frequency, and a short Attack follows it: −58 dB THD at 40 Hz at the defaults, −32.5 dB at Attack 0.1 ms, Release 20 ms.

**The design.** The band's change holds for half the period of its detector's lower −3 dB edge before it may release: f·(√(1 + 1/4Q²) − 1/2Q) for bells and notches (0.62 f at Q 1), Freq/2 for a low shelf, Freq for a high shelf and Tilt. The hold restarts whenever the target reaches the change, with ≥ (a strict > leaves a target pinned at the full Range unheld, and −48 dB in the hardest case). It's a counter per dynamic band, checked every 8 samples where the gain is worked out. This is MULTICOMP-S1's design; spectral bands aren't affected (S4 covers them).

From round 2's model (THD of the output, a dynamic bell at the tone, Q 1):

| Settings | 40 Hz | 60 Hz | 100 Hz | 200 Hz |
|---|---|---|---|---|
| Defaults, 6 dB past Threshold | −58.2 → −133.5 | −65.3 → −138.5 | −74.5 → −157.5 | −87.6 → −179.6 |
| Attack 0.1, Release 20, Reach 3, Range −12, 3 dB past | −32.5 → −149.3 | −38.4 → −157.5 | −46.9 → −167.2 | −58.3 → −179.9 |

A 100 Hz burst's onset stays at 22.5 ms; its release to under 1 dB moves from 154.8 to 155.8 ms.

**A/B.** An 808 or a bass guitar with a dynamic bell at its fundamental (60-100 Hz), Attack 1 ms, Release 20 ms, Range −6, 3-6 dB past Threshold; band 1's dynamic low shelf on a kick at the defaults.

**Tests.** The table's rows under −100 dB; the 100 Hz burst's onset within 1 ms of today and its release within 5 ms; a 1 kHz band's timing within 0.5 ms.

## 3. EQ-S3: Auto gain matches loudness (revision 1)

**Today** the trim cancels the curve's pink-weighted power (`EqDsp.cpp:1282-1337`), which weights 20-40 Hz as much as 2-4 kHz. A +6 dB low shelf at 100 Hz comes out 1.46 LU quieter after the trim, a +6 dB high shelf at 8 kHz 0.81 LU louder.

**The design.** The same average over the 96 points, each weighted by BS.1770's K-weighting's power response at that point as well as the pink weight, worked out once at prepare for the rate. Nothing changes on the audio path; the trim is still worked out only when bands change.

From round 2's model, the loudness left after the trim on a mix-like spectrum (4.5 dB/oct), today against K-weighted: low shelf 100 Hz +6 −1.10 → +0.36 LU; high shelf 8 kHz +6 +0.37 → −0.44; high pass 100 Hz +0.67 → −0.19; bell 60 Hz +6 −0.51 → +0.31. On pink noise every case is 0.00. The errors are a third to a half of today's, and their sign no longer depends on bass against treble.

**A/B.** Auto gain on, a mix with a +6 dB low shelf at 100 Hz, then a +6 dB high shelf at 8 kHz, toggling the band: does the level stay put?

**Tests.** On pink noise, each curve within 0.1 LU after the trim; on a 4.5 dB/oct spectrum within 0.5 LU.

## 4. EQ-S4: spectral levels over 1/6 octave (revision 1, if the A/B agrees)

**Today** each bin's level is its 3-bin power in one frame, so near a noisy bed the cut jitters bin by bin ("watery" artefacts).

**The design.** The level becomes the power summed over 1/6 octave around the bin (at least 3 bins), a running sum per frame and domain, in one frame as now, so a resonance is still caught within one hop. A sine fills fewer bins than the wider window, so the level is calibrated on a sine, as today's is, to read its RMS.

From round 2's model (pink noise, a 2 kHz Q 1 spectral bell at the band's median bin level, Range −6): per-bin swing 0.40 → 0.26 dB; the random part 26.7 → 30.3 dB under the signal; mean cut −1.13 → −0.82 dB (today's deeper cut is the jitter itself).

**CPU.** Under 1 % of the spectral stage.

**A/B.** A spectral band on a cymbal-heavy drum bus and on a breathy vocal, Threshold just under the bed. If the ABX can't hear it, S4 is taken out of revision 1 before release.

**Tests.** Swing under 0.3 dB, random part over 29 dB under; `docs/eq.md`'s resonance test unchanged (tone −9.0 dB, noise round it 0.0 dB); a sine reads its RMS within 0.1 dB.

## 5. EQ-S5: a proportional bell

**Parameter.** `bellShape` ("Bell shape"), Constant or Proportional, per instance, default Constant, appended, not automatable. Constant is today's, bit for bit. Per instance rather than per band, as Oxford's types are: it's a choice of EQ character, and 24 more parameters would crowd the band menus for little.

**DSP.** In Proportional, a Band (bell) type's Q becomes

`Q_eff = Q × √(max (|Gain|, 0.75 dB) / 12 dB)`

before the design. A bell at 12 dB is exactly today's; at 3 dB it's twice as wide; at 18 dB a fifth narrower. Q comes from the band's set Gain, not a dynamic band's moving change, so a dynamic bell keeps its width while it acts. Only bells change; shelves, notches, passes and Tilt don't. The graph draws the curve from the same design, and EQ Match fits its bands through it, so a match lands on the same curve in either shape.

Model (part 1), the bandwidth at half the peak's dB, Q 1:

| Gain | Constant | Proportional (Q_eff) |
|---|---|---|
| +1.5 dB | 1.39 oct | 3.31 oct (0.35) |
| +3 dB | 1.39 oct | 2.54 oct (0.50) |
| +6 dB | 1.39 oct | 1.90 oct (0.71) |
| +12 dB | 1.39 oct | 1.39 oct (1.00) |
| +18 dB | 1.39 oct | 1.15 oct (1.22) |

The area under the curve, which Oxford keeps nearly constant, goes from 2.6 to 33.9 dB·oct in Constant and from 5.4 to 29.1 in Proportional between 1.5 and 18 dB, so a small move does more and a large one less. The square root is the gentler of the fits: a Q proportional to gain itself would make a 3 dB bell four times as wide.

**Layout (mockup 94).** A fifth row in the EDIT drawer's first column, "Bell shape" with its dropdown at (124, 188, 110, 24), beside Analyzer's Channel row. Tooltip: "Constant keeps a bell's width at any gain. Proportional widens small boosts and cuts and narrows large ones, as many console EQs do."

**A/B.** Broad tone shaping on a mix and a vocal, 2-3 dB moves, Constant against Proportional at the same Freq and Q.

**Tests.** Constant bit-identical; Proportional at 12 dB equals Constant; at 3 dB the half-peak width is 2.54 octaves at Q 1; a gain sweep through 0 dB moves Q smoothly (no step at 0.75 dB).

## 6. EQ-S6: a frequency-dependent Subtle (later)

The review asked for this to be modelled once S1 has been heard, since much of today's "Subtle" sound may be S1's top-end loss. The design is set now so the batch is complete: Subtle gets Comp's emphasis pair around the curve, tilted to drive the lows harder, as a transformer does (a first-order low shelf of +6 dB at 120 Hz before the curve, its inverse after), with a small bias for some H2. It costs about a third of Character's 0.196 %. It changes what Subtle means, so it would reach new instances through a later revision, after its own model and A/B: S1's Subtle against S6's, matched in loudness, on a mix bus and a bass. If S1's Subtle is liked as it is, S6 is dropped (D6).

## 7. EQ-S7: an "Air 40k" factory preset

Band 4 a high shelf at 22.25 kHz, +4 dB, 6 dB/oct, the rest flat. At 48 kHz it's within 0.19 dB of a 40 kHz first-order air shelf below 20 kHz; at 44.1 kHz the frequency clamps to 0.48 fs and it's within 0.25 dB. Category Tone, beside Air (12 kHz +3, 12 dB/oct). No A/B: it's a starting point.

## 8. EQ-6 and EQ-10: longer lengths, a lighter window

**Lengths.** FIR length gains 32768 and 65536, appended after 16384 (not automatable, as now). Latency at 48 kHz, with today's partition of L/16: 18432 samples (384 ms) and 36864 (768 ms). They're for low cuts on sustained material and masters, not drums.

**Window.** Revision 1 replaces Blackman with Hann for every length (model part 2). At the same length Hann's worst error against the analog curve is about a third lower, and it costs nothing at high frequencies in the cases tried (a 10 kHz Q 8 cut and a 15 kHz 48 dB/oct low pass, both under 0.02 dB at any length or window):

| Worst error, 20 Hz-20 kHz | 2048 | 8192 | 16384 | 32768 | 65536 |
|---|---|---|---|---|---|
| 80 Hz high pass 12 dB/oct, Blackman | 6.09 dB | 0.58 | 0.15 | 0.04 | 0.01 |
| same, Hann | 4.39 | 0.36 | 0.09 | 0.02 | 0.01 |
| 40 Hz Q 4 −9 dB, Blackman | 7.48 | 3.71 | 1.82 | 0.64 | 0.18 |
| same, Hann | 7.24 | 3.09 | 1.35 | 0.43 | 0.12 |

Kaiser (β 6) falls between the two. Round 2 asked the note to add pre-ring: a 60 Hz Q 2 +6 dB bell's pre-ring (its 1 ms RMS over −60 dB of the peak) starts 10 ms before the hit at 2048, 26 ms at 8192, and stays at 27 ms from 16384 up, whatever the window: past that point the filter's own pre-ring is all there, and longer lengths only add accuracy. The manual says so.

**EQ-10.** Today's partition is L/16, so the number of partitions stays 16 at any length and the average cost per sample grows only with the FFT's size. What grows is the burst: at 65536 the 8192-point transforms and the 16 multiply-adds per bin come once every 4096 samples, in one host block. The build measures the average and the worst callback at 32768 and 65536 (48 kHz, 128 samples). Only if the worst callback is over budget do those two lengths get non-uniform partitions on `core.md`'s engine (small partitions first, larger ones for the tail, as Verb's convolver does; Gardner, Wefers), with the latency kept at L/2 + L/16. Lengths 2048 to 16384 keep today's partitions either way. Redesigning the FIR when a band moves also costs four times 16384's at 65536; the build times it while a band handle is dragged.

**Tests.** Per-length error against the analog response for the model's cases; Hann in revision 1, Blackman in revision 0; latency at each length; the average and worst callback at 32768 and 65536 reported (48 kHz, 128 samples, one band).

## 9. EQ-7: Natural Phase

Proposed dropped (D8). Round 2 found the matched minimum-phase bands within a few degrees of the analog phase wherever it can matter, so a Natural Phase mode would change little that anyone could hear, for a large job.

## 10. Decisions for you

- **D1. S1, S2, S3 and Hann together in revision 1;** S4 with them only if its ABX hears it.
- **D2. Bell shape per instance,** Q scaled by the square root of gain, from the set Gain (mockup 94).
- **D3. FIR lengths 32768 and 65536;** non-uniform partitions for those two only if their worst callback needs it.
- **D4. Hann for every length in revision 1** (Kaiser was close; Hann is better here).
- **D5. The Air 40k preset.**
- **D6. S6 modelled and decided after S1 is heard;** dropped if S1's Subtle is liked as it is.
- **D7. S5 has no per-band option.**
- **D8. EQ-7 dropped.**

## 11. Order of work and release

One push: revision 1 (S1, S2, S3, Hann, and S4 behind a build switch until its ABX), Bell shape, the two lengths with EQ-10 (after `core.md`'s engine is in), the Air 40k preset, tests (a legacy render for revision 0, the parameter count in the host harness and legacy-state tests), manual and checklist. Then the A/Bs on your clips. S6 follows, after S1's A/B.

## As built (11 December 2026, branch `p6-eq-rev`)

One push, as section 11 says. Code: `plugins/eq/src/EqDsp.*`, `EqSpectral.*`, `LinearPhase2.*`, `EqProcessor.*`, `EqEditor.*`, and `UniformConvolver`'s size limit (4 to 6). Tests: `tests/EqRound2Tests.cpp`, with `tests/LegacyEqV175Dsp.*` and `tests/LegacyLinearPhase2V175.*` (the engine before round 2, for revisions 0 and 1). A/B file: `docs/research/phase6/ab/eq-round2.json` (`"old": 1`).

- **Revision 2, not 1.** Step 4 had already used revision 1 for Linear phase on LinearPhase2, so this note's revision 1 is revision 2.
- **S1** as designed; the curve's input a sample ago is kept beside ADAA's state. Model, measured as the tests do: flat to 0.0001 dB at 44.1 and 48 kHz from 20 Hz to 20 kHz at -40 dBFS; THD 0.0246 / 0.0978 / 0.3843 % (Subtle) and 0.108 / 0.4239 / 1.5997 % (Warm) at -18, -12 and -6 dBFS; Warm's DC with a 0.9 sine at 100 Hz under -300 dBFS.
- **S2** as designed. Its THD settles slowly at 40 Hz (the change ratchets up to the target's peaks), so the test runs 2^17 samples: model -119 dB at 40 Hz, -129 to -144 above, under the hardest settings too; revision 0 -57.9 and -32.2 dB at 40 Hz. Burst timing: 100 Hz onset 22.67 ms both, release 155.0 against 156.0 ms; 1 kHz unchanged.
- **S3 is adaptive** (user, 11 December 2026), after this finding. The note's "mix-like spectrum (4.5 dB/oct)" in `sound/eq-sound-model.py` is `mixw = (f / 1 kHz)^-0.15` on power, a tilt of 0.45 dB/oct, so it measured a 3.45 dB/oct spectrum. On a real 4.5 dB/oct spectrum today's pink trim leaves +0.04 (low shelf 100 Hz +6), -0.55 (high shelf 8 kHz +6), -0.11 (high pass 100 Hz) and +0.41 LU (bell 60 Hz +6); the K-weighted trim leaves +1.50, -1.36, -0.97 and +1.24 LU. K-weighting is exact on pink noise and worse on a mix's spectrum; weighting by K and the 4.5 dB/oct tilt is exact on a mix and misses pink by up to 1.5 LU. Today's trim sits between the two, and no fixed weighting is right on both. So the engine learns the input's spectrum and weights each point by K-weighting times it:
  - an 8192-point Hann frame every 4096 samples (doubling with the rate), of every channel, skipped under -70 dBFS; each point's power is the mean of the bins within 1/12 octave of it (at least one bin) times its frequency, and each frame's shape is normalised to sum to 1;
  - averaged by frame count from a 4.5 dB/oct starting shape that counts as 1 s of audio, then with a 10 s memory; the learned shape survives `reset()` and starts again at `prepare()`;
  - the grid is the 96 points carried on above 20 kHz at the same spacing to 0.49 of the rate (128 points at most), since a shelf at 8 kHz also lifts 20 to 24 kHz: without them the model left +0.30 LU there;
  - the curve's power per point is cached when bands change, and the weighted sum redone after each frame. A chunk ends where a frame does, and the frame counts from the next sample, so the trim moves at the same sample whatever the block sizes (an offline render test covers it);
  - revision 2 also works the trim out again when Auto gain is switched back on: before, it kept 0 dB until a band changed. Revisions 0 and 1 keep that.
  - Model `eqr2_ag` (pink, 4.5 dB/oct and white above 3 kHz, all high-passed at 20 Hz; low shelf 100 Hz ±6, bell 3 kHz +6, high shelf 8 kHz +6, high pass 100 Hz, bell 60 Hz +6; loudness from 8 s to 21.8 s): within 0.15 LU in every case over four noise draws. Content below 20 Hz, which the grid doesn't see, is what's left (up to 0.2 LU with unfiltered 4.5 dB/oct noise). CPU: two 8192-point FFTs per 4096 samples, about 0.05 % at 48 kHz.
- **S4** as designed, behind `EqDsp::spectralSixthOctave` (on). The half-width at bin k is `round (0.0578 k)`, at least 1 (three bins), so below bin 26 (1.2 kHz at 48 kHz) nothing changes. Each width is calibrated on a sine as the three bins are; past 8 bins the calibration is within 0.0001 dB of 8's, so wider windows use it. A running sum per frame and domain.
- **EQ-6**: Hann at revision 2 for every length. 32768 and 65536 run on LinearPhase2 at any revision (no old project has them), with 16 partitions, so their worst callback is one partition's FFT (2048 and 4096 points). LinearPhase2 now allocates for 65536 taps at prepare: about 12 MB per instance at 48 kHz (3 MB before), twice that at 96 kHz.
- **S5** in `EqProcessor::readBand`, so the audio, the detectors, the graph, Auto gain and Match all see Q_eff; `applyMatch` writes `Q / sqrt (max (|Gain|, 0.75) / 12)` so the band lands on the fitted curve. A dynamic bell with its set Gain at 0 dB gets a quarter of its Q.
- **S7** as designed, category Tone.
