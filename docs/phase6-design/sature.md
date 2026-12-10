# Phase 6 design note: Soul Sature

**Status: approved (user, 8 December 2026): every recommendation, the layouts and the proposed drops** (`README.md`). No code before it's approved.

This note covers everything approved for Sature that still needs a design:

| Item | What | Kind | How it reaches you |
|---|---|---|---|
| SATURE-S1 | Tape: record and playback emphasis replaces the fixed HF loss | sound fix | revision 1 |
| SATURE-S2 | Response: saturation tilted to the lows or the highs | parameter | appended, default 0 |
| SATURE-S3 | Dynamic: Tube's bias moves with the signal | parameter | appended, default 0 |
| SATURE-S4 | Head bump on Tape | parameter | appended, default 0 dB |
| SATURE-6 | Drift: slow fluctuation of Drive and bias (round 1, step 6) | parameter | appended, default 0 |
| SATURE-S5 | Hysteresis Tape | only if S1 isn't enough | not designed (D5) |

The reviews: `research/phase6/sound/sature.md` and `research/phase6/sature.md`. Model: `sature-model.py`, beside this note. Mockup: `reference/phase6/80__sature_p6_response_mockup.png`, drawn by `design/phase6-mockup-src/sature_response_mockup.py`.

Sature is at DSP revision 0. S1 makes **revision 1**. The four new parameters default to values that leave the sound as it is, so they need no revision. SATURE-4 (the linear-phase matched path as one FIR, step 5) is independent: nothing below touches the matched path.

## 1. One emphasis stage for S1, S2 and S4

All three are linear filters around the curve. They share one stage, built once.

- **Pre-emphasis E** acts on the band that's driven (`midBuffer`, and each outer band's buffer), at the base rate, before the up-sampler.
- The curve runs as today. `added` is still the curve's output minus its own linear reference, so it's 0 at low level whatever E does.
- **De-emphasis E⁻¹** acts on `added` after the down-sampler, at the base rate. `added` is 0 at low level, so quiet material comes out exactly as it went in, flat. Only what the curve changes is shaped.
- E is a cascade of first-order shelves: Tape's (S1) and Response's (S2). Each is minimum phase, so E⁻¹ is the same sections with zeros and poles swapped, and stable. Their coefficients move only when the Type crossfades or Response moves, and are recomputed every 16 samples with interpolation, as §4 rule 2 asks.
- **Head bump (S4)** is linear and belongs to the playback, so it's heard at every level. It isn't an emphasis. It's a peaking filter P on the band's linear part, added into the difference in the oversampled loop: `difference += TapeWeight × (P (in) − in)`, before the existing delay that lines `added` up with the matched path, so the alignment is automatic. Because E, P and E⁻¹ are linear, E⁻¹ (P (E x) − E x) = P (x) − x: the bump is exact whatever the emphasis. At 0 dB it adds exactly 0. It never reaches the matched path, which also feeds Dry.
- Comp's Character has first-order emphasis code (`CompDsp.cpp:94-96`). It moves to `fancy/dsp/Emphasis.h` unchanged, so Comp stays bit-exact, and Sature uses it.

**Cost.** Per channel and band: two first-order sections each way at the base rate for S1 and S2, and one biquad at the oversampled rate for S4 while it's above 0. That's about 2 to 3 % of Sature at 4x (its cost is mostly the oversampled curve). The one-pole HF loss it replaces (revision 1) runs at the oversampled rate, so S1 alone is about cost-neutral.

## 2. SATURE-S1: Tape's emphasis (revision 1)

**What changes.** In revision 1, Tape's one-pole HF loss (`TapeLoss`, blended in from Drive 12 to 36 dB) is gone. Tape gets the IEC 15 ips record curve as its pre-emphasis instead: a shelf with its zero at 35 µs (4.55 kHz) and a pole at 20 kHz (+12.9 dB at the top), scaled by the curve's Tape weight, so it fades in and out with the Type crossfade. Its exact inverse follows on `added`.

**Why IEC 35 µs.** Three curves were modelled (part 1): the review's 3 kHz +12 dB, IEC 35 µs and NAB 50 µs. All behave alike. IEC changes the least at low level and still meets the "loud highs compress first" test:

| Tone, output against input (dB): 100 Hz / 1k / 10k / 15k | Today | IEC 35 µs |
|---|---|---|
| Drive 12, −40 dBFS | 0.0 / 0.0 / 0.0 / 0.0 | 0.0 / 0.0 / 0.0 / −0.1 |
| Drive 24, −40 dBFS | −0.2 / −0.2 / **−1.5 / −2.4** | −0.2 / −0.2 / −0.7 / −1.1 |
| Drive 12, −18 dBFS | −1.4 / −1.4 / −1.4 / −1.4 | −1.4 / −1.4 / **−4.2 / −5.7** |
| Drive 12, −6 dBFS | −8.0 / −8.0 / −8.0 / −8.0 | −8.0 / −8.2 / **−14.0 / −16.0** |
| Drive 24, −6 dBFS | −19.0 / −19.0 / −20.4 / −21.3 | −19.0 / −19.2 / **−25.7 / −27.8** |

Today, the highs lose a fixed amount at every level, and loud highs compress like the lows. With emphasis, quiet highs keep their level and loud highs compress first.

**On full mixes** (part 1b, pink noise), the 8-16 kHz band against 100-500 Hz at Drive 24: today −1.4 dB at −30 dBFS and −0.4 at −18. With emphasis it's +0.3 and +1.0, as bright as the input plus the curve's harmonics. Emphasis darkens only what's loud *in the highs* (cymbals, sibilance, bright guitars), not a whole mix. That's how tape behaves, and the A/B judges it: a drum bus and a bright acoustic guitar at Drive 12 and 24, Tape, auto gain on, against today's Tape at matched loudness.

**Auto gain.** The table is measured on pink noise at −18 dBFS (`tools/sature-gaintable`). Tape's rows are measured again with the emphasis, as a second table that revision 1 reads. The model's +0.3 to +1.0 dB in the top band suggests a change of a few tenths of a dB.

**If the blind test doesn't prefer it,** S1 leaves revision 1 and the IEC shelf becomes one of Response's settings instead (D2): a "Tape HF" position at +100.

**Tests.** A −40 dBFS sweep at Drive 12, Tape, is flat within 0.2 dB from 20 Hz to 20 kHz; at −6 dBFS and Drive 12, 10 kHz loses at least 5.5 dB more than 100 Hz; Drive 0 with Wet 0 and Dry 0 dB is flat within 0.1 dB; Type crossfade Tape to Tube: no step above −80 dB; revision 0 renders unchanged.

## 3. SATURE-S2: Response

**Parameter.** `response`, "Response", −100 to +100, default 0, bipolar, appended. A state without it reads 0.

**DSP.** A first-order tilt shelf pivoting at 1 kHz, up to ±12 dB at the extremes, in E. Negative values emphasise the lows, so the lows saturate first; positive values emphasise the highs. Its inverse is in E⁻¹, so at any setting quiet material keeps its tone. That's the difference from Tone (after the curve, a fixed EQ) and the Pre cuts (before it, not undone). It applies to every Type, the mid band and the outer bands, and stacks with Tape's shelf in revision 1.

**Auto gain.** Response changes how hard the curve is driven, so the table gains a Response axis at −100, −50, 0, 50, 100, interpolated, measured by the same tool. Response 0 reads today's table to the bit.

**Tests.** Response 0: bit-identical; ±100 on a −40 dBFS sweep at Drive 12: flat within 0.2 dB; −100 on a bass DI: H2 and H3 of 80 Hz at least 6 dB above Response 0's at the same Drive, while 5 kHz content's distortion falls; a sweep of Response under moving audio: no step above −80 dB.

## 4. SATURE-S3: Dynamic (Tube)

**Parameter.** `dynamic`, "Dynamic", 0 to 100 %, default 0, appended. It acts in proportion to the curve's Tube weight (from the negative limit, 1 at 1.4 and 0 at 1.0), as Tape's loss follows the Tape weight. It's greyed unless Type is Tube.

**DSP.** At the oversampled rate, per channel: an envelope of |u| (u = the driven signal), attack 5 ms, release 100 ms. The bias becomes `bias − 0.4 × Dynamic × TubeWeight × envelope`. That's grid conduction charging the coupling capacitor, as in Pakarinen and Yeh's review. The DC the curve makes at that bias, `shape (bias)`, is subtracted every sample in place of today's fixed DC, so the moving bias changes the harmonics without a thump. ADAA takes the biased argument as today; the bias moves slowly against the oversampled rate.

**Model** (part 2): Tube at Drive 12, a 220 Hz note at −12 dBFS with a 400 ms decay. H2 and H3 against the fundamental:

| Bias shift at full | Start (0-20 ms) H2 / H3 | Sustain (150-250 ms) H2 / H3 |
|---|---|---|
| 0 (today) | −28.5 / −24.0 dB | −35.0 / −30.5 dB |
| 0.2 | −51.0 / −24.2 dB | −37.6 / −31.5 dB |
| 0.4 | −29.5 / −25.0 dB | −27.7 / −33.2 dB |

At 0.4, the note's sustain gets 7 dB more even harmonics than today while its attack stays about as it was: the note "blooms" as it holds. The full-scale shift is 0.4 (D3), and the knob scales it.

**Auto gain** follows the static table. The moving bias changes loudness by under 0.3 dB in the model's note (to measure in the push).

**Cost.** One envelope (a compare and a one-pole) and one extra `shape` evaluation per oversampled sample while Dynamic is above 0 and the Tube weight is above 0: about 4 % of Sature at 4x.

**Tests.** Dynamic 0: bit-identical; the model's note: H2 in the sustain within 1 dB of the model's; no DC step above −60 dB when a burst starts; Type other than Tube: no change.

## 5. SATURE-S4: Head bump

**Parameter.** `bump`, "Head bump", 0 to +3 dB, default 0, appended. It applies in proportion to the Tape weight, and is greyed unless Type is Tape.

**DSP.** A peaking biquad at 60 Hz, Q 1.0 (the Neve 542's 15 ips bump), in the curve's loop as section 1 describes: at the oversampled rate (or the base rate with Oversampling Off), on the band's linear part, added into the difference before its alignment delay.

**Default.** 0 for every instance. If the A/B prefers a bump on Tape (a bass DI and a kick at Drive 12, with 1.5 dB against none), new instances can take 1.5 dB as their default, the way Comp's S3 changes Hold's: an old project's state stores the parameter, and a state from before it reads 0 (D4).

**Tests.** 0 dB: bit-identical; +3 dB: a −40 dBFS sweep at Drive 12 shows +3.0 ± 0.2 dB at 60 Hz and under 0.2 dB above 500 Hz; Type other than Tape: no change.

## 6. SATURE-6: Drift

**Parameter.** `drift`, "Drift", 0 to 100 %, default 0, appended. Every Type.

**DSP.** Once per block of 32 samples, each channel's random walk takes a step: a seeded generator (so offline renders repeat), smoothed by a second-order low-pass at 0.5 Hz. At 100 %, Drive wanders by up to ±0.5 dB and the bias by up to ±0.02. Left and right get independent walks, correlated by 0.7, so the image doesn't swim. Auto gain follows the moving Drive through the table, so loudness doesn't drift.

**Cost.** Negligible: a random number and two one-poles per 32 samples per channel.

**Tests.** 0: bit-identical; 100 %: Drive's excursion within ±0.5 dB over 60 s; the same seed renders the same; loudness over 10 s windows within 0.1 dB.

## 7. Layout: a third drawer tab, "Response"

Sature's EDIT drawer has two full tabs, Shape and Tone and stereo. The four knobs don't fit without squeezing either one, so the drawer gets a third tab at the same tab width: the tab group grows from 210 to 315 px. Mockup 80:

- Four knobs in a row, the drawer's 70 × 99 knob (as Offset), centres 150 px apart from drawer x 75: **Response** (bipolar, its pointer at 12 o'clock at 0), **Head bump**, **Dynamic**, **Drift**.
- Under each, a three-line note in the drawer's note style. Head bump is greyed unless Type is Tape, and Dynamic unless it's Tube, as the outer bands' knobs are when their band is off. The mockup shows Tape, so Dynamic is greyed.
- One line at the foot: "Response, Head bump and Dynamic act on the mid band and the outer bands."
- The window size doesn't change. Each knob has typed values (click the value, or Ctrl-click the knob), as every `Knob` has.

The Shape tab's outer-bands note ("Type, Character, Tone and Tape HF loss are the mid band's") becomes "Type, Character, Tone and Response are the mid band's" in revision 1, since the HF loss is gone.

## 8. Decisions for you

- **D1. The emphasis curve:** IEC 15 ips 35 µs (recommended), NAB 50 µs, or the review's 3 kHz +12 dB.
- **D2. If S1 is rejected by the blind test,** the IEC shelf becomes a Response setting rather than being dropped (recommended; it's what your review said).
- **D3. Dynamic's full-scale bias shift** of 0.4 (the model's "bloom" case), with the A/B on a snare and a piano at Drive 12.
- **D4. Head bump's default** 0 for now; 1.5 dB for new instances only if the A/B prefers it.
- **D5. S5 (hysteresis)** isn't designed now. It gets its own note only if S1's blind test shows emphasis isn't enough, as your review said.
- **D6. The third tab's name**, "Response" (recommended), or "Colour".

## 9. Order of work and release

One push: the emphasis stage and `Emphasis.h` (Comp bit-exact), revision 1's Tape, the four parameters, the tab, the two new auto-gain tables, tests, manual, checklist. Then the A/B on your clips: S1 against today's Tape, D3's Dynamic, D4's bump.

## As built (10 December 2026, branch `p6-sature-rev2`)

One push, as section 9 says: the emphasis stage, revision 1's Tape, the four parameters, the Response tab, the new auto-gain tables, tests, manual, checklist, and an A/B file for S1 (`docs/research/phase6/ab/sature-round2.json`, `"old": 0`). Code: `plugins/sature/src/SatureDsp.*`, `SatureProcessor.cpp`, `SatureEditor.*`; helpers in `fancy-core/include/fancy/dsp/Saturation.h`; tables in `tools/sature-gaintable/Main.cpp`. Tests: `tests/SatureRound2Tests.cpp`.

- **Section 1's move of Comp's emphasis** wasn't needed: Comp's emphasis is already `fancy::dsp::saturation::Tilt` in `Saturation.h`, which Sature now uses too. Comp is untouched.
- **E and E^-1** run at the base rate per band and channel, worked out again only when Response or the Tape weight moves (each sample while either moves, not every 16 samples: cheaper to keep exact than to interpolate). Flat, `Tilt` passes the sample through, so the defaults render to the bit.
- **Head bump** is `(G - 1) x k x band-pass (reference)` added to the difference, where the reference is the curve's linear reference (the ADAA's two-sample average), so it lines up with the curve's output. It's also scaled by the path's linear gain (auto gain times Drive): unscaled, at Drive 12 with auto gain it measured short of its dB, since the wet path's linear gain isn't 1. Scaled, the wet path at low level is gain x Drive x P (x), exactly the bump's dB.
- **Dynamic and Drift** shift the curve's argument and take the moved bias's DC, `shape (bias + shift)`, off each sample. Drift steps every 32 samples: two one-poles at 0.5 Hz on a seeded xorshift, scaled to a spread of 0.5 and through tanh, so it stays inside +-0.5 dB and +-0.02. Auto gain follows each channel's moved Drive through the table, for the mid band and each running outer band.
- **Auto gain's new tables** cover every Type at Response -1, -0.5, +0.5 and +1, and Tape with its emphasis at all five points. Between points the gain is interpolated. Response 0 without the emphasis reads the v1.7.5 table through the same arithmetic.
- **Tests, checked against the model at the plugin's rates first** (E at 48 kHz, the curve at 4x; the design's figures were at 192 kHz):
  - At -6 dBFS and Drive 12, 10 kHz loses 6.7 dB more than 100 Hz (the test asks 5.5).
  - Tape at -40 dBFS is flat to 0.12 dB at 15 kHz. The 20 kHz point runs at 96 kHz, since at 48 kHz it sits on the oversampler's band edge.
  - Response at +-100 stays within 0.15 dB.
  - Response -100 at -24 dBFS lifts 80 Hz's H2 by 14.4 dB and H3 by 18.5 dB. At -12 dBFS the curve is saturated and the rise collapses, so the test runs at -24.
  - Drive 0's flatness runs at -40 dBFS: at -20 dBFS, Tape's shelf alone rounds 16 kHz by about 0.5 dB.
- **Dynamic's DC (user, 10 December 2026).** Subtracting `shape (bias + shift)` takes off the moved bias's DC at rest, but a note's own DC changes with the curve's asymmetry, so it rose with each loud note: under the 5 Hz DC filter, a bump about 30 ms long at -37.6 dB when a -12 dBFS burst starts at Drive 12 (run 48648416457; the test's limit is -60). As built: while Dynamic's shift isn't 0, the curve is also run without it (its own ADAA state, taken from the main one when Dynamic starts), and Dynamic's own part, the difference, passes a 2nd-order 50 Hz high-pass (`dynamicHighPassHz`) before it's added back. The model gave -47, -52, -59 and -66 dB for 20, 30, 50 and 80 Hz; the user chose 50 Hz. Below about 50 Hz a bass note loses part of its bloom. Cost: a second curve evaluation per oversampled sample while Dynamic is on a Tube curve.
- **Response's quiet-tone test** runs at -50 dBFS: at -40, Response's 12 dB lift on top of Drive 12 puts the tone near -13 dBFS peak at the curve, which compresses it 0.33 dB at 20 Hz (run 48648416457). E and its inverse cancel exactly at low level.
- **CPU:** `sature round2 cpu measurement`. Figures to come from the run.
