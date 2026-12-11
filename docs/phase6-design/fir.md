# Phase 6 design note: Soul FIR

**Status: approved (user, 8 December 2026): every recommendation, the layouts and the proposed drops** (`README.md`). No code before it's approved.

This note covers everything approved for FIR that still needs a design:

| Item | What | Kind | How it reaches you |
|---|---|---|---|
| FIR-S1 | Gate and Compressor read the main lobe's summed power | sound fix | revision 1 |
| FIR-S2 | Subtract's a priori SNR over at least 7 frames, at most 200 ms | sound change (taste) | revision 1 |
| FIR-S3 | Resonance's detector rises in 20 ms and falls in 40 ms | sound fix | revision 1 |
| FIR-S4 | EQ mode without Reduce artifacts' smoothing | sound fix | revision 1 |
| FIR-S5 | EQ mode draws the realised curve | display | with the next release |

The reviews: `research/phase6/sound/fir.md` (round 2) and `research/phase6/fir.md` (round 1). Model: `fir-model.py`, beside this note, for S2's larger sizes and a first look at FIR-7; round 2's model (`sound/fir-sound-model.py`) has the figures quoted for S1, S3 and S4. Mockup: `reference/phase6/95__fir_p6_realised_curve_mockup.png`, drawn by `design/phase6-mockup-src/fir_realised_curve_mockup.py`.

FIR has no DSP revision yet: step 3's FIR-4 and FIR-6 were bit-exact. S1 to S4 make **revision 1**, each in its own mode, so a project in another mode renders as before even at revision 1. Revision 0 keeps today's code, and a legacy render test per mode proves it. Convolve L/R isn't touched. FIR-1, 2, 3 and 5 (step 4 and 5) are rounding or latency only and are designed in `core.md`; FIR-7 and FIR-8 are step 6, parameter items not yet chosen (section 6).

## 1. FIR-S1: Gate and Compressor read the summed main lobe (revision 1)

**Today** each bin's detector takes the loudest of the five bins round it (`SpectralEngine.cpp:177-191`). A steady tone between two bins reads up to 2.1 dB low (the window's scalloping), and a sung note's vibrato swings it frame by frame: a −20 dBFS note at 1 kHz with ±30 Hz of vibrato reads −24.7 to −20.4 dB. At 4:1 that is a 3 dB tremolo; Gate 1 dB under the note shuts on 90 % of frames.

**The design.** `measureLoudest` becomes the sum of the five bins' power, times a calibration worked out once per engine (at prepare, for its FFT size): a unit sine on a bin and one half-way, averaged, so a sine reads its power wherever it falls. It's a running sum over the five bins, as cheap as the running max. Gate's precomputed thresholds (`smallestLoudestAt`, `:207`) go through the same measure. The sidechain's reach (±2 bins) is the same.

From round 2's model: a steady tone reads within 0.1 dB anywhere between bins; the vibrato note reads −20.3 to −20.0 dB, its cut at 4:1 stays within 4.3 to 4.5 dB, and Gate never shuts.

**What changes for noise.** Steady noise reads 2.8 dB higher than today's loudest bin, so a threshold set on noise bites 2.8 dB sooner. That's the price of reading a tone right, and new instances only see it; the manual says so.

**A/B.** A sung vocal with vibrato and a sustained violin: Compressor 4:1, Threshold 6 dB under the held notes; then Gate with Threshold a few dB under them, Floor −40. Revision 0 against 1, matched in loudness. Listen for tremolo and chopping on the held notes.

**Tests.** A unit sine on a bin and half-way reads 0 ± 0.1 dB at 1024, 4096 and 16384; the vibrato note within 0.5 dB, its 4:1 cut swinging under 0.5 dB, and Gate at −21 dB never shutting; "a 1 kHz sidechain reduces only bins near 1 kHz" passes; revision 0 renders as v1.7.5.

## 2. FIR-S2: Subtract's a priori SNR over 7 frames, at most 200 ms (revision 1)

**Today** the decision-directed SNR's time constant is 10 + 190 × Smoothing ms (`SpectralEngine.cpp:950`): 76.5 ms at the default 35 %, whatever the FFT size. Per frame that's a weight of 0.757 at 4096 and 0.107 at 32768, far from Ephraim and Malah's 0.98, so the large sizes chirp: isolated bins spring out of the floor, and the noise is left at −15.5 dB when Reduction promises −18.

**The design.** The time constant used is

`max (10 + 190 × Smoothing, min (7 frames, 200 ms))`,

where a frame is the hop, N/4. Smoothing keeps its range and meaning; the floor applies only where 7 frames is longer than Smoothing's own constant. At 48 kHz and the default Smoothing it changes nothing at 2048 and below (7 frames there is 74.7 ms); at 44.1 kHz 2048's 7 frames is 81.3 ms, so 2048 changes slightly there. The cap of 200 ms is new since round 2: the model rerun at the larger sizes, as the review asked, found that 7 frames at 8192 and above (299 ms to 1.2 s) costs a quiet tone 6 to 9 dB more than today, and that 200 ms is already enough there.

Model part 1, white noise at −40 dB rms with its own profile, the defaults; the residual and chirps per second after Reduce artifacts, then a 1 kHz tone's steady gain in that noise. Each row draws its own noise, so the tone figures carry about ±0.7 dB of spread:

| Size | Constant | Residual | Chirps/s | Tone −60 dBFS | −56 | −50 |
|---|---|---|---|---|---|---|
| 4096 | today 76.5 ms | −15.5 dB | 20.8 | −6.4 dB | −2.4 | −0.6 |
| | **S2: 7 frames, 149 ms** | −17.4 | 0.5 | −8.4 | −2.4 | −0.6 |
| 8192 | today | −15.5 | 54.3 | −6.5 | −2.5 | −0.6 |
| | 7 frames uncapped, 299 ms | −17.9 | 0.0 | −12.4 | −2.8 | −0.6 |
| | **S2: 200 ms** | −17.6 | 0.7 | −6.5 | −2.1 | −0.5 |
| 16384 | today | −15.8 | 78.0 | −5.2 | −2.2 | −0.6 |
| | 7 frames uncapped, 597 ms | −18.0 | 0.0 | −11.8 | −2.9 | −0.5 |
| | **S2: 200 ms** | −17.5 | 0.0 | −5.8 | −2.2 | −0.5 |
| 32768 | today | −16.7 | 19.0 | −4.3 | −1.9 | −0.5 |
| | 7 frames uncapped, 1.2 s | −18.0 | 0.0 | −13.4 | −3.9 | −0.7 |
| | **S2: 200 ms** | −17.5 | 0.7 | −5.2 | −2.1 | −0.5 |

So with the cap the chirps go at every size from 4096 (under 1 per second), the noise meets Reduction within 0.6 dB, and a tone 20 dB under the noise loses at most 2 dB more than today (at 4096; within the spread at the larger sizes). A tone 16 dB under or louder is within 0.4 dB. A cap of 150 ms leaves 0.7 to 1.7 chirps per second and 300 ms costs more on the tone at 32768, so 200 ms is the middle. That's the trade Cappé describes, and why S2 is taste.

**A/B.** Tape hiss or room tone under a quiet acoustic guitar and under speech, Learn on the hiss, the defaults at 4096, and again at 16384; revision 0 against 1, matched in loudness. Listen to the tails and pauses (twinkling against a smooth bed) and to the guitar's decays (cut short or not).

**Tests.** At 4096, under 3 chirps per second and the residual within 1 dB of Reduction; the −50 dBFS tone within 0.1 dB of today at every size; 1024 and 2048 bit-exact with revision 0 at 48 kHz and the default Smoothing; the constant used at each size and rate as the formula says.

## 3. FIR-S3: Resonance's detector rises in 20 ms and falls in 40 ms (revision 1)

**Today** the detector has its own fixed 80 ms smoothing (`:1042`, `:1124-1137`) before Attack and Release, so a resonance 12 dB over the noise round it reaches 5 dB of cut only 128 ms after its onset at Attack 5 ms, and the cut lasts 192 ms after it stops. A snare's ring or a sibilant is mostly over first.

**The design.** Two coefficients in place of one: the smoothed ±1-bin power rises with a 20 ms constant when the new power is above it and falls with 40 ms when below. Attack and Release then set the speed, as their labels say. No parameter, no CPU.

From round 2's model: 5 dB of cut 21 ms after the onset; under 1 dB 149 ms after the end, 43 ms sooner; broadband noise loses 0.11 dB at worst (Depth 24 dB, every Sharpness, white and pink), against Q2.7's limit of 0.5 dB. The Q2.7 model had found up to 0.5 dB at 40 ms, round 2's port 0.07: the C++ test 3 decides before anything else is built on it.

**A/B.** A snare with a ringing tone, the Harsh Vocal preset on a sibilant vocal, and Resonance Tamer on an acoustic guitar. Revision 0 against 1. Listen to the ring's first 100 ms and for dips after each sibilant.

**Tests.** The model's tone reaches 5 dB of cut within 30 ms and is under 1 dB within 160 ms of its end; Q2.7's tests 2 to 5 pass unchanged, test 3 (broadband under 0.5 dB) included.

## 4. FIR-S4: EQ mode without Reduce artifacts' smoothing (revision 1)

**Today** EQ mode's per-bin gain is smoothed across bins by Reduce artifacts' [¼ ½ ¼] (`:1013-1018`), on by default, as if the mask moved. A drawn −12 dB cut 1/6 octave wide at 60 Hz is heard at −3.3 dB at 4096; half that loss is the smoothing. For a static mask it buys nothing: what the realised filter can't explain stays at −42 dB either way, even for a drawn 60 dB brickwall.

**The design.** At revision 1 the smoothing is skipped in EQ mode. The cut above is then heard at −6.9 dB, the one at 120 Hz at −8.1 instead of −4.9. Reduce artifacts keeps its value and its meaning in the other modes, whose masks move; in EQ mode the checkbox is greyed (mockup 95), with the tooltip "Not used in EQ mode: the curve doesn't move, so there are no artifacts to reduce." Revision 0 instances keep it live in EQ mode, as today.

**A/B.** A mix with a drawn 1/6-octave −12 dB cut at 80 Hz (a boomy room note), and a drawn brickwall at 18 kHz, at 4096 and 16384. Revision 0 against 1.

**Tests.** The 60 Hz cut realises −6.9 ± 0.3 dB at 4096; the brickwall's unexplained part stays under −40 dB; the checkbox's value is kept and saved while it's greyed.

## 5. FIR-S5: EQ mode draws the realised curve

**What's drawn (mockup 95).** A second line over the drawn curve: what the engine actually applies at the current FFT size, the drawn curve sampled at the engine's bins and passed through the analysis-synthesis kernel (and Reduce artifacts' smoothing in a revision 0 instance with it on), drawn at the display's resolution. It's dashed, a light purple (#DEC4EC) 1.5 px wide, under the points, and the legend gains "heard" before "input". The drawn curve stays the one you edit; the dashed line can't be grabbed. Where the two lines agree, which is almost everywhere above a few hundred Hz, the dashes sit on the curve; where a narrow bass cut is beyond the size's resolution, they show how much of it is heard, and a larger FFT size closes the gap.

It's worked out on the message thread when the curve or the size changes, from the same mask the audio uses; nothing on the audio thread. No parameter and no option: the "Show analysis" checkbox doesn't hide it, since it isn't analysis.

**Check.** None by ear. The line meets round 2's model 5 at 1024, 4096 and 16384 (the 60 Hz cut at −6.9 dB at 4096 in revision 1, −3.3 in revision 0); a screenshot test.

## 6. FIR-7 and FIR-8 (step 6, not in this batch)

Both are parameter items deferred to step 6, waiting to be chosen. Two findings for when they are:

- **FIR-7, an offline-quality Subtract rule.** Round 2 asked that its model be compared with S2, not today. A first port of the log-spectral amplitude rule (Ephraim and Malah 1985) in place of Wiener, with the same smoothing, floor and release (model part 2), is worse at 4096: residual −11.5 dB and 122 chirps per second with today's constant, −13.5 dB and 31 per second with S2's, against S2's Wiener at −17.4 and 0.5. Its −60 dBFS tone is no better (−6.9 against −8.4 dB, within the spread of a dB or so), since it gives more gain at low SNR to noise as much as to the tone. So the rule alone isn't the answer; FIR-7, if chosen, needs a speech-presence estimate with it (as OM-LSA does), modelled before its note.
- **FIR-8, zero-latency Resonance.** Its delay is all the detector's lag, so its model should start from S3's detector.

## 7. Decisions for you

- **D1. S1, S3 and S4 in revision 1,** as the review proposed.
- **D2. S2 with a 200 ms cap.** Uncapped, a quiet tone at 8192 and above loses 6 to 9 dB more than today; capped, about as today, and the chirps still go. If its ABX at 4096 can't hear the difference, S2 still goes in for 8192 and above, where today's chirps are worst (54 and 78 per second).
- **D3. The realised curve dashed light purple, labelled "heard",** always shown in EQ mode (mockup 95).
- **D4. Reduce artifacts greyed in EQ mode** at revision 1, its value kept.
- **D5. FIR-7 not built on log-spectral amplitude alone;** it waits for step 6 with a presence estimate.

## 8. Order of work and release

One push: revision 1 (S1, S2, S3, S4), the realised curve and the greyed checkbox, tests (a legacy render per mode at revision 0, the parameter count unchanged), manual and checklist. Then the A/Bs on your clips, S3's test 3 first. Nothing here needs `core.md`'s engine.

## As built (11 December 2026, branch `p6-fir-rev`)

One push, as section 8 says. Code: `plugins/fir/src/SpectralEngine.*`, `FirShared.h` (`latestDspRevision = 2`), `FirGraph.*` (S5), `FirEditor.*` (S4's checkbox), `fancy-core/include/fancy/dsp/StftFrames.h` (the windows exposed, read-only). Tests: `tests/FirRound2Tests.cpp` and S3's test in `tests/FirQ27Tests.cpp`, against `tests/LegacyFirV175Engine.*` (the engine before round 2). A/B file: `docs/research/phase6/ab/fir-round2.json` (`"old": 1`).

- **Revision 2, not 1.** Step 4 had already used revision 1 (P6-FIR-1, 2 and 3), so this note's "revision 1" is revision 2; revisions 0 and 1 render as before round 2, checked to the bit in every mode at 1024 and 4096.
- **S1:** `measureLoudest` sums the five bins' power and multiplies by `loudestCalibration`, worked out at construction from the engine's own analysis window (a sine on a bin and half-way, against its loudest bin on a bin). Model: within 0.006 dB at every offset, at every size, Low latency's window too. `smallestLoudestAt` needed no change: the summed power is in the same units, so Gate's thresholds compare as before.
- **S2** as designed. At 4096 the 7 frames are 149 ms, so the cap of 200 ms applies from 8192. At 1024 and 2048 the default Smoothing's 76.5 ms is longer, so they render as revision 1 to the bit (tested).
- **S3** as designed: the rise and fall constants replace the 80 ms one at revision 2. Q2.7's tests 2 to 5 run at revisions 0 and 2.
- **S4** as designed. The checkbox is greyed (alpha 0.4, disabled) only in EQ mode at revision 2.
- **S5:** `SpectralEngine::realisedCurve` works the response out exactly rather than by measuring: the mask's circular impulse response times the windows' cross-correlation, normalised at lag 0, transformed at 4N (at least 65536) points. It meets the model's measured response within 0.06 dB (60 Hz at 4096: -7.11 against -7.05). FirGraph recomputes it when the shown EQ curve's version, the size, the revision, Low latency, Reduce artifacts or the rate changes, and draws it after the curve, before the points.
- **Test figures** (from the models, measured as the tests do):
  - S1: Compressor 2:1 at -30 on a -20 dB sine gives 5.00 dB at 0, ¼ and ½ a bin (revision 1 half-way: 3.95). The vibrato note through Gate at -21: the output's 1024-sample level dips at most 1.41 dB (revision 1: 41 dB).
  - S2: residual -17.3 dB at 4096 and -17.5 at 8192 (revision 1: -15.4, -15.0); a -50 dBFS tone loses 0.57 dB either way.
  - S3: the tone's 5 dB of cut, timed to the frame's end and over two noise draws, 69 to 112 ms after the onset, and under 1 dB 209 to 231 ms after the end; revision 0 is 43 to 64 ms later each time. The note's 21 and 149 ms were timed from frame centres on one draw, so the test checks bounds with a hop's margin and that revision 2 is at least 20 ms sooner.
  - S4/S5: the engine's measured response meets `realisedCurve` within 0.2 dB at 1024, 4096 and 16384, revisions 1 and 2, for cuts at 60 Hz and 1 kHz.
- **Not built as tests:** S2's chirps per second (the residual and tone tests stand in for it) and S4's brickwall's unexplained part (no new check: S4 only removes a smoothing).
- **Memory and CPU:** S1 adds a sum of five per bin in Gate and Compressor; the calibration's DFT runs once per engine (about 1 M operations at 32768, on the engine-building thread).
