# Phase 6: DSP review, the plan

**Status: approved** (user, 30 November 2026; the five decisions are recorded in section 4). Items marked *param* or *layout* still need their own design note and approval before any code (user, 29 November 2026). The research is in `docs/research/phase6/` (the brief, one file per plugin, and `core.md` for `fancy-core`); each item below is described there in full, with its evidence, its test and its sources. This file only orders them.

How to read the tables:

- **Output:** *bit-exact* items change no saved project's sound and can ship freely; *changes* items become the default for new instances, and projects saved before them keep the old path through the DSP revision (P6-CORE-1), as the user decided on 29 November 2026.
- **Approval:** *param* (a new or appended parameter), *layout*, *dep* (a new dependency). Items with none still need the usual approval of the item itself.
- **Priority** is the review's: H, M, L. Effort S, M, L.

## 1. What the review found, across the suite

Most of the suite already uses the best known method for its main blocks (TPT filters, Linkwitz-Riley with compensation, FDN with an orthonormal matrix, ADAA with oversampling, decision-directed Wiener, look-ahead limiting with box smoothing, a matched path in Sature). The findings are mostly in the details, and the same few patterns recur:

| Pattern | Where | Kind |
|---|---|---|
| A mono bus processed as stereo (the second channel a copy or zeros) | MultiComp, Gate, TS, DS, Exciter, Sature | performance, bit-exact: up to half the cost on mono tracks |
| No check for non-finite input, so one NaN stops the plugin until reload | DS, DS-Mini, Kicker, Room (a feedback network: permanent) | correctness, bit-exact for finite input |
| `log10`/`pow` every sample only for meters and history, or to compare with a threshold in dB | Limit, Gate, TS, DS, FIR, Chorus, Room, Kicker, Verb's ducker | performance, bit-exact (monotonic conversions, or a cached linear threshold) |
| `pow` for a gain of exactly 0 dB, or twice for linked channels | Comp, MultiComp, Gate, TS, DS, FIR | performance, bit-exact |
| Integer `%` and library `floor` in inner loops | the shared limiter, Comp, Limit, DS, Exciter, Sature, EQ, Verb; Room's 56 `floor` calls per sample | performance, bit-exact |
| Envelopes that ripple at twice a bass note's frequency and so distort it | TS's detector, Kicker's sub, Gate's expander and state machine, Comp's and MultiComp's short RMS | quality, changes output |
| Parameters used without smoothing | DS's Threshold and Range (and DS-Mini's Amount), Delay's Mod rate, Random, Character Amount and Duck threshold | correctness (§4 rule 2), changes output only while they move |
| JUCE's fallback FFT on Windows (scalar, a spin lock, and heap scratch at 32768 points, which FIR uses) | FIR, EQ, Verb, MultiComp, DS | performance and the real-time rule; changes output on Windows only |
| Work for features that are off | Exciter at Harmonics 0 % (the default: nearly all of its 1.37 %), DS's linear phase computing bands it never uses, detector cuts blended out | performance, bit-exact |
| Tails not reported | Chorus, Harmony; Delay and Verb not infinite when they should be | correctness, bit-exact |

## 2. Order of work

1. **P6-CORE-1, the per-plugin DSP revision.** Every *changes* item depends on it, so it goes first, alone, with the legacy-state tests.
2. **The shared, bit-exact speed-ups and fixes in `fancy-core`** (one push or two): CORE-2 (`Smoother`), CORE-4 (crossover stage 0), CORE-5 (the limiter: no `%`, phases together), CORE-7 (FTZ around Compare), CORE-10 (wet ducker and gate). CORE-8 (detector cuts) moved to step 3 on 30 November 2026: it changes the sound at switch-on, so it needs each plugin's revision. They speed up up to eight plugins at once and change no sound.
3. **Each plugin's bit-exact items and its correctness items**, plugin by plugin, in the order of section 3 (largest gains first). Bit-exact items can be batched per plugin; the legacy render tests prove them.
3b. **FancyBench A/B (P6-BENCH-1, section 5)**, once step 3 is done and before v1.7.5 is released: every sound change in step 3's revisions goes through section 5's rule first, and so does every later one.
4. **The shared FFT and convolution path** (CORE-3, with FIR-1, FIR-2, EQ-5, VERB-1, MULTICOMP-8): the largest single change, *changes* on Windows only.
5. **Output-changing quality items**, plugin by plugin.
6. **Features that need a parameter or layout**: each its own design note and, where the layout changes, a mockup, as for Phase 4.

Releases (user, 30 November 2026): **v1.7.5** for steps 1 to 3 (no sound changes for saved projects, faster everywhere, the NaN guards, and the unsmoothed-parameter fixes for new instances only, since smoothing changes the sound while a control moves). The later releases are chosen when step 3 is done; the suggestion was step 4 and the first quality items next, step 6 after.

## 3. The items, plugin by plugin

### fancy-core (`docs/research/phase6/core.md`)

| Item | What | Kind | P | Effort | Output | Approval |
|---|---|---|---|---|---|---|
| CORE-1 | A per-plugin DSP revision in the state | enabler | H, first | S | bit-exact | |
| CORE-2 | `Smoother` settles when a step makes no progress; a block API | correctness, perf | H | S | bit-exact (stuck smoothers land, < 2e-9) | |
| CORE-3 | One convolution and STFT path on our own FFT (no lock, no heap) | perf, real-time | H | L | changes (Windows) | |
| CORE-4 | Shared stage 0 in `MinPhaseCrossover` | perf | H | S | bit-exact | |
| CORE-5 | `TruePeakLimiter`: no `%`, phases computed together | perf | H | S | bit-exact | |
| CORE-6 | `OutputCeiling` at Limit's true-peak settings | correctness | M | S | changes (ceiling on) | |
| CORE-7 | FTZ/DAZ around the Compare stage | correctness | M | S | denormals only | |
| CORE-8 | Skip `DetectorFilter`'s cuts while blended out | perf | M | S | bit-exact while off | |
| CORE-9 | Report the tail in every plugin that rings | correctness | L | S | bit-exact | |
| CORE-10 | `WetDucker`/`WetGate` without per-sample `log10` while idle | perf | L | S | bit-exact | |
| CORE-11 | SIMD polyphase IIR oversampling | perf | L | M | changes | dep if HIIR |

### Soul Comp (`comp.md`)

| Item | What | Kind | P | Effort | Output | Approval |
|---|---|---|---|---|---|---|
| COMP-1 | Skip the gain `pow` at 0 dB; cache make-up | perf | H | S | bit-exact | |
| COMP-2 | No per-sample `%` (with CORE-5) | perf | H | S | bit-exact | |
| COMP-3 | Settled EQ smoothers and off cuts not run | perf | M | S | bit-exact while off | |
| COMP-4 | Limiter interpolator vectorised (= CORE-5) | perf | M | S | bit-exact | |
| COMP-5 | Feedback detection before make-up and Character | correctness | M | S | changes | |
| COMP-6 | Detector EQ and steep cuts at the base rate when oversampling | perf | L | M | changes | |
| COMP-7 | Ripple-free low-frequency detector | quality | L | M | changes (when chosen) | param |
| COMP-8 | True-peak margin for the output limiter (= CORE-6) | quality | L | S | changes | |
| COMP-9 | Peak/RMS crest blend detector | feature | L | M | default bit-exact | param |

### Soul MultiComp (`multicomp.md`)

| Item | What | Kind | P | Effort | Output | Approval |
|---|---|---|---|---|---|---|
| MULTICOMP-1 | Skip the detector `log10` below the knee | perf | H | S | bit-exact | |
| MULTICOMP-2 | Snap the follower to 0 under 1e-6 dB, so `pow` stops | perf | H | S | changes (< 1.2e-7) | |
| MULTICOMP-3 | Shared stage 0 of each split (= CORE-4) | perf | H | S | bit-exact | |
| MULTICOMP-4 | High band as all-pass minus low-pass | perf | M | M | changes (rounding) | |
| MULTICOMP-5 | Mono buses once | perf | M | M | bit-exact | |
| MULTICOMP-6 | Linear phase: the last band from the delayed input | perf | M | S | changes (rounding) | |
| MULTICOMP-7 | Linear phase: partition work spread over callbacks (moved to step 4, inside CORE-3: not bit-exact after all; user, 30 November 2026) | perf | M | M | changes (rounding) | |
| MULTICOMP-8 | Linear phase on a real FFT (with CORE-3) | perf | M | M | changes | |
| MULTICOMP-9 | Feedback detection before band Gain | correctness | M | S | changes | |
| MULTICOMP-10 | Ripple-free detector for low bands | quality | L | M | changes (when chosen) | param |
| MULTICOMP-11 | Settled smoothers per band | perf | L | S | bit-exact | |
| MULTICOMP-12 | Oversampling 2x/4x | feature | L | M | default bit-exact | param |
| MULTICOMP-13 | Fixed latency while Look moves | quality | L | S | changes | |

### Soul Limit (`limit.md`)

| Item | What | Kind | P | Effort | Output | Approval |
|---|---|---|---|---|---|---|
| LIMIT-1 | Keep pending gain reduction across Lookahead and Style changes (model: overs up to +9 dB reach the clamp) | correctness | H | M | changes (while moving) | |
| LIMIT-2 | Interpolators: phases together; skip the scan while it fails | perf | H | S | bit-exact | |
| LIMIT-5 | No `%` per sample (with CORE-5) | perf | H | S | bit-exact | |
| LIMIT-3 | History and clip display in the linear domain | perf | M | S | bit-exact | |
| LIMIT-4 | Dither last (today Output scales the dithered signal) | correctness | M | S | changes | |
| LIMIT-6 | Skip the link `pow` without reduction | perf | L | S | bit-exact | |
| LIMIT-7 | Ceiling's gain delayed by the latency | correctness | L | S | changes (while moving) | |
| LIMIT-8 | Weighted noise shaping | quality | L | S | changes | param if appended |
| LIMIT-9 | Attack separate from Lookahead | feature | L | M | default bit-exact | param |
| LIMIT-10 | Coupled multiband allocation | quality | L | L | changes (2-4 bands) | maybe param |

### Soul Gate (`gate.md`)

| Item | What | Kind | P | Effort | Output | Approval |
|---|---|---|---|---|---|---|
| GATE-1 | Meters and history in the linear domain | perf | H | S | bit-exact | |
| GATE-2 | State machine on a held level (hysteresis works on bass) | correctness | H | S | changes | |
| GATE-3 | Hold in expander mode (model: THD −33 dB → −148 dB) | correctness | H | S | changes (expander) | |
| GATE-4 | Mono buses once | perf | M | S | bit-exact | |
| GATE-5 | Expander `pow` at 0 dB; off cuts | perf | M | S | bit-exact | |
| GATE-7 | Levels compared in the linear domain | perf | M | M | bit-exact | |
| GATE-8 | De-bleed from complementary outputs | quality | M | S | changes (De-bleed) | |
| GATE-12 | Output ceiling (= CORE-6) | correctness | M | S | changes | |
| GATE-6 | One crossover for audio and detector | perf | L | S | changes | |
| GATE-9 | Transient rise in the linear domain | perf | L | S | bit-exact | |
| GATE-13 | Small clean-ups | perf | L | S | bit-exact | |
| GATE-10 | Adaptive decay | feature | L | M | default bit-exact | param |
| GATE-11 | 24 and 48 dB/oct detector filters | feature | L | S | default bit-exact | param |
| GATE-14 | A 10 ms lookahead choice | feature | L | S | default bit-exact | param |

### Soul TS (`ts.md`)

| Item | What | Kind | P | Effort | Output | Approval |
|---|---|---|---|---|---|---|
| TS-1 | 25 ms hold on the level envelope (model: bass THD −14...−47 dB → −111 dB) | quality | H | S | changes | |
| TS-2 | History in the linear domain | perf | H | S | bit-exact | |
| TS-3 | One `pow` when linked; skip the Sustain window | perf | M | S | bit-exact | |
| TS-4 | Mono and Mid/Side detection once; one ring | perf | M | S | bit-exact | |
| TS-5 | Off detector filters (= CORE-8) | perf | M | S | bit-exact while off | |
| TS-6 | Measure the Dry phase with Clip oversampled | verification | L | S | | |
| TS-7 | Two-band mode | feature | L | M | default bit-exact | param, layout |

### Soul DS and DS-Mini (`ds.md`, `ds-mini.md`; one engine)

| Item | What | Kind | P | Effort | Output | Approval |
|---|---|---|---|---|---|---|
| DS-1 | Linear phase: convolve only the bands used (about half of 4.82x Comp) | perf | H | S | bit-exact | |
| DS-2 | Gains: skip `pow` at 0 dB; one when linked | perf | H | S | bit-exact | |
| DS-3 | Bell coefficients and filter design only when they change | perf | H | S | bit-exact | |
| DS-4 | Sanitise non-finite input | correctness | H | S | bit-exact | |
| DSMINI-1 | DS-Mini's equivalence tests follow every engine item | verification | H | S | | |
| DS-11 | Smooth Threshold and Range (DS-Mini's Amount) | correctness | M | S | changes (while moving) | |
| DS-5 | Meters and history without per-sample conversions | perf | M | S | audio bit-exact | |
| DS-6 | No `%`; mono once | perf | M | S | bit-exact | |
| DSMINI-2 | Auto Amount from the engine's band | perf | L | S | changes (Auto on) | |
| DS-7 | Lookahead to 10 or 15 ms | feature | L | S | default bit-exact | param |
| DS-8 | A sibilance classifier (Pro-DS Single vocal) | feature | L | L | when chosen | param |
| DS-9 | 2x in Wide mode (measure first) | quality | L | M | when chosen | param |
| DS-10 | A spectral de-essing mode | feature | L | L | when chosen | param, layout |

### Soul EQ (`eq.md`)

| Item | What | Kind | P | Effort | Output | Approval |
|---|---|---|---|---|---|---|
| EQ-1 | Skip settled bands' per-step logs | perf | H | S | bit-exact | |
| EQ-2 | Settled blocks in one pass | perf | H | M | bit-exact | |
| EQ-3 | SSE2 for Stereo bands | perf | H | M | bit-exact | |
| EQ-4 | Show the realised linear-phase response | correctness (display) | H | S | bit-exact | layout if a label |
| EQ-5 | Linear phase on our FFT (with CORE-3) | perf | M | M | changes (Windows) | |
| EQ-6 | Longer linear-phase lengths, lighter window | quality | M | S | changes | param (length) |
| EQ-8 | Modulation test, then decide the topology | verification | M | S/M | | |
| EQ-7 | Natural Phase | feature | L | L | when chosen | param |
| EQ-9 | Analyzer power averaging, fractional-octave smoothing | quality (UI) | L | S | audio bit-exact | maybe param |
| EQ-10 | Non-uniform partitions (with EQ-6) | perf | L | M | changes | |
| EQ-11 | Small clean-ups | perf | L | S | bit-exact | |

### Soul FIR (`fir.md`)

| Item | What | Kind | P | Effort | Output | Approval |
|---|---|---|---|---|---|---|
| FIR-1 | Our FFT: no lock, no heap at 32768 (with CORE-3) | perf, real-time | H | M | changes (Windows) | |
| FIR-2 | Two channels per complex transform | perf | H | M | changes | |
| FIR-3 | Frame work spread over the hop from 1024 points (the bench's 97.7 % block) | perf | H | M | changes (latency + N/8, new instances) | |
| FIR-4 | EQ mode's mask only when the curve changes | perf | M | S | bit-exact | |
| FIR-5 | Subtract's smoothing as a running sum | perf | M | S | changes (rounding) | |
| FIR-6 | Small bit-exact savings | perf | M | S | bit-exact | |
| FIR-7 | An offline-quality Subtract rule | quality | L | M | when chosen | param |
| FIR-8 | A zero-latency Resonance option | feature | L | L | when chosen | param |

### Soul Exciter (`exciter.md`)

| Item | What | Kind | P | Effort | Output | Approval |
|---|---|---|---|---|---|---|
| EXCITER-1 | Don't run the wet path at Harmonics 0 % (the default: 1.37 % → about 0.05 %) | perf | H | S | bit-exact while 0 | |
| EXCITER-2 | Mono buses once | perf | H | S | bit-exact | |
| EXCITER-3 | SIMD half-band FIR (shared with Kicker, Sature) | perf | M | M | bit-exact if lanes are channels | |
| EXCITER-4 | Small savings | perf | L | S | bit-exact | |
| EXCITER-5 | ADAA's half sample compensated at Off | quality | L | S | changes (Off) | |
| EXCITER-6 | 3-4 bands | feature | L | M | default bit-exact | param, layout |

### Soul Sature (`sature.md`)

| Item | What | Kind | P | Effort | Output | Approval |
|---|---|---|---|---|---|---|
| SATURE-1 | Mono buses once | perf | H | S | bit-exact | |
| SATURE-2 | Settled fast paths (Spread, settings, shaper per Type) | perf | M | S | bit-exact | |
| SATURE-4 | Linear phase: the matched path as one base-rate FIR | perf | M | M | changes (rounding) | |
| SATURE-5 | SIMD half-bands (= EXCITER-3) | perf | M | M | | |
| SATURE-3 | No `%` | perf | L | S | bit-exact | |
| SATURE-6 | Slow curve fluctuation | feature | L | S | default bit-exact | param |

### Soul Kicker (`kicker.md`)

| Item | What | Kind | P | Effort | Output | Approval |
|---|---|---|---|---|---|---|
| KICKER-1 | A ripple-free sub envelope (model: sub THD −27...−38 dB → −113 dB) | quality | H | S | changes (Sub) | |
| KICKER-2 | Sanitise non-finite input | correctness | H | S | bit-exact | |
| KICKER-3 | Only the chosen path once the mode fade settles | perf | L | S | changes (rounding) | |
| KICKER-4 | Settled smoothers; Duck's ends without `log10` | perf | L | S | bit-exact | |
| KICKER-5 | ADAA on the soft clip at Off | quality | L | S | changes | |
| KICKER-6 | A pitch-detecting tracker | feature | L | L | when chosen | param |

### Soul Delay (`delay.md`)

| Item | What | Kind | P | Effort | Output | Approval |
|---|---|---|---|---|---|---|
| DELAY-1 | Smooth Mod rate and Random; continuous read centre | correctness | H | S | changes (while moving) | |
| DELAY-2 | Share the loop's shaping when it equals the output's | perf | H | S | bit-exact | |
| DELAY-3 | Settled fast path for plain taps | perf | M | M | bit-exact | |
| DELAY-4 | Rings only for taps in use | memory | M | M | bit-exact | |
| DELAY-5 | Tape glide speed cap and band-limited fast reads | quality | M | M | changes | |
| DELAY-6 | Smooth Character Amount and Duck threshold | correctness | M | S | changes (while moving) | |
| DELAY-7 | ADAA on Tape and Saturate | quality | L | S | changes | |
| DELAY-8 | Flutter, and wow following the time | feature | L | M | when used | param |
| DELAY-9 | BBD clock at the chip's rate | quality | L | S | changes (BBD) | |
| DELAY-10 | Infinite tail while it can ring forever | correctness | L | S | bit-exact | |
| DELAY-11 | Feedback polarity and Stretch | feature | L | M | when used | param |
| DELAY-12 | Interleaved rings, 2-wide loop | perf | L | M | bit-exact | |

### Soul Chorus (`chorus.md`)

| Item | What | Kind | P | Effort | Output | Approval |
|---|---|---|---|---|---|---|
| CHORUS-1 | Report the tail | correctness | M | S | bit-exact | |
| CHORUS-2 | Ducking without per-sample `log10`/`pow` while idle | perf | L | S | bit-exact | |
| CHORUS-3 | Off filters and off voices' smoothers | perf | L | S | bit-exact while off | |
| CHORUS-4 | A light BBD model for Age | quality | L | M | changes (Age) | |
| CHORUS-5 | Age's saturation oversampled or ADAA (measure first) | quality | L | S | changes (Age) | |

### Soul Verb (`verb.md`)

| Item | What | Kind | P | Effort | Output | Approval |
|---|---|---|---|---|---|---|
| VERB-1 | Convolver on `ComplexFft` (with CORE-3) | perf | H | M | changes (Windows) | |
| VERB-2 | Keep the tail on an IR swap (ring-out) | quality | H | M | changes (during swaps) | |
| VERB-3 | FTZ/DAZ on the convolver worker | correctness | H | S | denormals only | |
| VERB-4 | Infinite tail while frozen | correctness | M | S | bit-exact | |
| VERB-5 | Freeze capture without allocation, half the FFTs | correctness, perf | M | S | changes | |
| VERB-6 | Real-time worker on macOS; one worker per instance | perf | M | M | | |
| VERB-7 | Modulate's LFO at control rate | perf | M | S | changes | |
| VERB-8 | Small clean-ups | perf | L | S | bit-exact | |
| VERB-9 | Larger last partition at high rates | perf | L | M | changes | |
| VERB-10 | Block-form direct FIR | perf | L | M | changes | |
| VERB-11 | Source position in the IR | feature | L | L | when chosen | param, layout |

### Soul Room (`room.md`)

| Item | What | Kind | P | Effort | Output | Approval |
|---|---|---|---|---|---|---|
| ROOM-1 | Sanitise non-finite input (a NaN stays in the network for ever) | correctness | H | S | bit-exact | |
| ROOM-2 | Integer-cast floors (56 library calls per sample) | perf | H | S | bit-exact | |
| ROOM-3 | Whole-sample reads when settled; reuse the knot's sine | perf | M | S | bit-exact | |
| ROOM-4 | Gate and Ducking without per-sample conversions while idle | perf | L | S | bit-exact | |
| ROOM-5 | Random modulation as a choice | quality | L | S | default bit-exact | param |
| ROOM-6 | Fade a dropped ringing network | correctness | L | S | changes (rare) | |
| ROOM-7 | Distance | feature | L | M | default bit-exact | param, layout |

### Soul Harmony (`harmony.md`)

| Item | What | Kind | P | Effort | Output | Approval |
|---|---|---|---|---|---|---|
| HARMONY-1 | Cubic grain reads | quality | H | S | changes | |
| HARMONY-2 | Exact speed-ups | perf | H | S | bit-exact | |
| HARMONY-3 | Quality High's detector capped at 48 kHz | perf | M | S | changes (≥ 88.2 kHz) | |
| HARMONY-4 | Bypass not faded by a reconfiguration | correctness | L | S | bypassed output only | |
| HARMONY-5 | MIDI in 0-sample blocks and past the block end | correctness | L | S | bit-exact | |
| HARMONY-6 | Report the tail (= CORE-9) | correctness | L | S | bit-exact | |
| HARMONY-7 | Sustain pedal in MIDI mode | feature | L | S | bit-exact without CC 64 | |
| HARMONY-8 | Per-voice formant offset | feature | L | M | default bit-exact | param, layout |
| HARMONY-9 | Spectral-envelope engine | quality | L | L | when chosen | param |

## 4. Decisions for the user

1. **Approve P6-CORE-1** (the DSP revision) as the mechanism for every *changes* item, in place of hidden parameters such as Delay's `satCurve`. **Approved** (user, 30 November 2026), as proposed: one hidden revision per plugin, nothing on screen, no upgrade command; an old project gets the new sound by inserting a fresh instance. The manual and the website explain this from v1.7.5 on (user, 30 November 2026; a standing decision in `docs/PROGRESS.md`).
2. **Approve the order of section 2**, and what the first release carries. **Approved** (user, 30 November 2026): the order as written; steps 1 to 3 ship as v1.7.5, not v1.8.0.
3. **For each plugin**, approve, drop or defer its items; the *param* and *layout* ones each get a design note (and a mockup where the layout changes) before any code, as in Phase 4. **Decided** (user, 30 November 2026), by one rule:
   - **Approved:** every item whose Approval column is empty, whether bit-exact or *changes* (a *changes* item reaches new instances only, through P6-CORE-1), and the verification items. FIR-3 waits for decision 5; CORE-11 and EXCITER-3 follow decision 4.
   - **Deferred to step 6:** every item marked *param* or *layout*. Each gets its design note before the user decides on it.
   - **The four in between,** approved without a parameter: LIMIT-8 replaces the shaped-dither curve (new instances); EQ-4 draws the realised curve with no warning label; EQ-9 changes the analyzer's existing smoothing to a power average with fractional-octave smoothing, with no new option. **LIMIT-10 is deferred** (large; its Python model comes first).
4. **CORE-11 and EXCITER-3** could use HIIR (WTFPL) as is, which is a new dependency, or the same designs written in `fancy-core`. **Decided** (user, 30 November 2026): use HIIR if our own code would only match it, write our own only if it would be better. So:
   - **CORE-11 uses HIIR as is** (a new dependency, approved). Written ourselves from the same published design, it would be the same filters with less tuned SIMD, so no better. Still measured first: if the oversampler is a small share of Exciter, Kicker and Sature, the item is dropped and HIIR is not added.
   - **EXCITER-3 is our own code.** It vectorises today's JUCE half-band FIR across channels, which keeps the output bit-exact; HIIR has only IIR filters, so it can't do this.
5. **FIR-3** adds N/8 samples of latency at 1024 to 4096 points for new instances (to cut the worst callback). Old projects keep today's latency. Approve or keep today's latency and accept the spikes. **Approved** (user, 30 November 2026): new instances take the extra N/8 (at the default 4096, 4608 samples in place of 4096: 96.0 ms at 48 kHz).
6. **Hearing a sound change.** **Decided** (user, 1 December 2026): a change of sound becomes the default for new instances only by section 5's rule. Measurements and blind tests do the work an untrained ear can't, and FancyBench gets the mode that produces them (P6-BENCH-1). The user's REAPER test projects from earlier releases weren't kept, so the old engine is heard through FancyBench, or through reference projects saved with v1.7.4 before a Phase 6 build is installed.

## 5. Hearing a sound change: FancyBench A/B and the decision rule

Every *changes* item is proven with numbers (THD, steps, flatness), but a number doesn't say whether the change is heard, or whether it's liked: a fix that removes distortion can also remove grit someone wanted. Small differences are hard to judge by ear without training, and a judgement made sighted ("this one is new, so it must be better") isn't evidence. So the judging is done by measurement first and blind listening second, on the user's own material, which never leaves the user's PC.

### P6-BENCH-1: FancyBench's A/B mode

**What it does.** For one plugin and one setting, it renders the user's clips through the plugin's old engine (DSP revision 0, as a project saved before Phase 6 runs it) and through its newest engine. For each clip it writes:

- `old.wav` and `new.wav`, 32-bit float at the clip's rate, aligned for the reported latency;
- `difference.wav`, new minus old, so the change can be heard on its own, which is far easier than hearing it in the mix;
- `new-matched.wav`, the new render scaled to the old one's RMS (the scale is reported), so a loudness change can't sway a blind test; `old.wav` and `new-matched.wav` go straight into an ABX tool;
- a section in `report.md`: the level of each render, the difference's level against the signal (RMS over the clip, and the worst 400 ms window), where the difference sits (energy per octave, 31 Hz to 16 kHz), and the decision rule's step 1 verdict.

**How it's run.** A test file, as for FancyBench's other tests (`docs/bench.md`), with a new test:

```json
{
  "name": "Gate revision 1 on the user's drums",
  "sampleRate": 48000,
  "plugins": [ { "label": "Soul Gate", "path": "%FANCY_VST3%/Soul Gate.vst3", "preset": "gate-toms.vstpreset" } ],
  "tests": { "revisions": { "clips": "C:/dev/fancy-plugs-private/clips", "settings": [ "preset", "extreme" ] } }
}
```

`settings` can name more than one setting, so each item's checklist can add an exaggerated one (`extreme`, given as `params`) where the old artefact is obvious: hearing it there first makes it easier to listen for at normal settings. Clips are mono or stereo WAV or AIFF, 5 to 60 s. They and the renders stay in the user's private folder (`C:/dev/fancy-plugs-private/`, like `reference/`). Only `report.md`, which holds numbers, comes back to the conversation.

**How it gets the old engine.** Two instances of the same bundle get the same preset and `params`. One is left as it is: a fresh instance runs the newest revision. For the other, FancyBench takes the instance's state, removes the `dspRevision` attribute from our plugin's own state inside the VST3 state (JUCE's wrapper holds it as the component state), and loads it back, as a host loads a v1.7.4 project. It then reads the state back to check it now says revision 0, and stops with an error if it doesn't. It does this only for our plugins (`com.fancyplugs.*`); nothing is added to the plugins themselves, and the revision stays hidden, as decision 1 has it.

**Checks.** A Catch2 test of the state rewrite (a revision-0 state in, as `DspRevisionTests.cpp` builds one). FancyBench's CI smoke run gets an A/B case on a synthetic clip: Gate at revision 0 and 1 on a bass tone around Threshold must differ, and a plugin with no sound-changing revision (latest revision 0) must give a difference of exactly zero.

**Cost.** No new dependency (WAV and AIFF through JUCE). FancyBench's other tests are unchanged. `docs/bench.md` gets a "Hearing a change" section with the steps: clips, test file, run, ABX tool, what to send back.

*As built* (1 December 2026): the `revisions` test (`tools/bench/src/Revisions.cpp`), the state rewrite in `tools/bench/src/Revision.h` (header only: our binary-XML state found by its "VC2!" header and `stateVersion` attribute inside the VST3 component state, the attribute removed, JUCE's private-data trailer kept), checked by `tests/DspRevisionTests.cpp`; the smoke run's A/B check (Gate differs, EQ nulls exactly); `docs/bench.md`, "Hearing a change". `settings` is an object (name to extra params) or a list of names with the params under `params`; renders go to `<clips>/renders/<label>/` unless `output` is given.

### P6-BENCH-2: moves in the A/B (approved by the user, 1 December 2026, with 512-sample blocks)

**Why.** `revisions` renders still settings, so a change that only sounds different while a control moves, a switch flips or the plugin is bypassed renders identically on both engines and is reported as inaudible without being tested. Nine of step 3's revision-1 changes are like that: CORE-8 (Comp, Gate, TS), DS-11 (DS, DS-Mini), LIMIT-1, LIMIT-7, EXCITER-1, DELAY-1, DELAY-6, CHORUS-3 and HARMONY-4. Each item's unit test already proves the fix on a synthetic signal; this lets them go through section 5's rule on the user's clips as the others do.

**What it does.** A setting can move parameters during the render, the same way on both engines. A setting's object takes a reserved key, `moves`, a list; every other key is a parameter, as today:

```json
"settings": {
  "harmonics-on-off": { "Harmonics": "0", "moves": [ { "param": "Harmonics", "kind": "jump", "from": "0", "to": "60", "period": 2 } ] },
  "threshold-ride":   { "moves": [ { "param": "Threshold", "kind": "glide", "from": "-40", "to": "-10", "period": 4 } ] }
}
```

- `jump`: the value alternates between `from` and `to` every `period` seconds (a square wave, as the `clicks` test does), so a clip of 20 s has ten switches to judge. A single switch is a `period` longer than the clip.
- `glide`: the value travels from `from` to `to` and back, in a straight line in the parameter's normalised range, over `period` seconds each way (a triangle), as host automation of a knob does.
- `start` (seconds, default 1): when the moving starts; before it the parameter holds `from`, so both engines settle first.
- `param` is the parameter's name as in `params`; `Bypass` names the host's bypass (`AudioProcessor::getBypassParameter()`), which isn't in the plugin's own list. Values are typed as in `params` and resolved once, through the same `resolveValue`.

**How.** The values are set at the start of each block, as a host's automation reaches a plugin (no sample-accurate automation in our plugins), through `Rig::render`'s per-block callback, which `clicks` already uses. Every setting, moving or still, renders in today's 512-sample blocks (the user, 1 December 2026: REAPER's usual buffer, so a glide steps as coarsely as a host's automation would), so the reports for still settings don't change. Both engines get the identical sequence of values at the identical sample positions, so any difference is the engines'. The aligning uses the latency each engine reports before the first block; where a move changes the latency (Harmony's Range, Limit's Lookahead), both engines change it alike, and the report says the latency moved.

**Report.** Each moving setting's section lists its moves. The windows, levels and step-1 verdict are as today; the worst 400 ms window will usually be one holding a switch or the fastest part of a glide, which is the moment to listen to in `difference.wav`.

**Files.** `docs/research/phase6/ab/` gets the moving settings, each against the item's own test case: Comp, Gate and TS Highpass jumping between off and 200 Hz while compressing or gating (CORE-8); DS Threshold and DS-Mini Amount gliding (DS-11); Limit Lookahead gliding 0.1 to 5 ms and Style jumping (LIMIT-1), Ceiling gliding -1 to -6 dB (LIMIT-7); Exciter Harmonics jumping 0 to 60 % (EXCITER-1); Delay Mod rate and Random gliding (DELAY-1), Tape Amount gliding and Duck threshold jumping (DELAY-6); Chorus Low cut and Keep bass mono jumping (CHORUS-3); Harmony bypassed with Range jumping (HARMONY-4). Chorus and Harmony get their own files; DS-Mini, TS too.

**Checks.** `TestFile.cpp` refuses a move with an unknown `kind`, a missing `param`, `from` or `to`, or a `period` under 10 ms, with a message naming the setting. The CI smoke run gets two cases on a synthetic clip: Exciter with Harmonics jumping must differ between revisions 0 and 1 (a still Exciter doesn't, so this proves the moves reach both renders), and EQ with a band's gain gliding must null exactly (no sound-changing revision, so this proves both renders get the same moves).

**Cost.** `tools/bench/` only (`Revisions.cpp`, `TestFile.cpp`, the smoke run) and `docs/bench.md`; no plugin changes and no new dependency. Its push changes no plugin, so CI runs in full once.

*As built* (1 December 2026, run 46702352700, green): as above, with the defaults the user approved (a jump every 2 s, a glide 4 s each way, from 1 s). `Rig::renderStereo` takes a per-block callback; `renderEngine` resolves the moves on each instance, sets each to `from` before the settle, and reports the latency after the last block. Also fixed: P6-BENCH-1's `parseTestFile` didn't know the `revisions` test, so every A/B file was refused (the smoke run calls `renderEngine` directly and never parsed one); `revisions` now needs `clips`, and its moves are checked. Smoke, on Windows and the Mac runner: Exciter still nulls exactly, with Harmonics jumping differs by 0.0052; EQ with Gain gliding nulls exactly. The files in `docs/research/phase6/ab/` now cover all fifteen revision-1 changes.

### The decision rule

For each *changes* item, before it becomes the default for new instances:

1. **Measure.** FancyBench A/B on the user's clips at the item's settings. If the difference is at least 60 dB under the signal in every 400 ms window (and under -90 dBFS wherever the signal itself is under -70 dBFS), the change is taken as inaudible: **the measured improvement ships**, with no listening needed.
2. **Hear what changed.** Otherwise the user first listens to `difference.wav` (and the `extreme` setting's) to learn what the change is. From round 2 (user, 12 December 2026) this is also a screen: the user plays each test's `difference.wav` at a normal mixing volume, and **a change whose difference can't be heard at all ships** without an ABX, since what isn't audible on its own can't be heard in the mix. Only the ones heard in the difference go to step 3. A comparison of two candidate builds (both fixes) skips the screen and goes to step 3's preference round. This trades a blind test for a sighted one, which this section was written to avoid, to cut round 2's 44 tests to the ones that may matter.
3. **ABX, blind.** `old.wav` against `new-matched.wav` in an ABX tool (Lacinato ABX on Windows and Mac, or foobar2000's ABX comparator on Windows), 16 trials. 12 or more right (p < 0.05) counts as heard. A run may stop early with the same verdict (user, 12 December 2026): at 12 right it's heard, and at 5 wrong 12 can no longer be reached, so it isn't. The preference round stops the same way (12 for one side, or 5 against it). Long lists are done over several sittings of about ten tests, since tired ears guess.
   - **Not heard:** the measured improvement ships.
   - **Heard:** a second blind round, "which do you prefer", 16 trials, without knowing which is which. **The new one preferred** (12 or more): it ships. **The old one preferred, or no clear preference:** it's taste, not a fix. Today's sound stays the default and, if worth it, the item becomes a step-6 choice (a parameter, with its own design note and approval), as COMP-7 and MULTICOMP-10 already are.
4. **Record** the numbers, the ABX scores and the outcome in the item's *As built*.

Old projects keep their sound either way (P6-CORE-1), so a wrong call only affects new instances, and a later revision can undo it.

**Step 3's sound changes go through it before v1.7.5 is released.** They're in revision 1 of their plugins, which no release has shipped, so any of them can still be taken out of revision 1: COMP-5 and CORE-8 (Comp), MULTICOMP-9, LIMIT-1, 4 and 7, GATE-2, 3 and CORE-8 (Gate), TS-5 (CORE-8), DS-11 (DS and DS-Mini), and, from 1 December 2026, EXCITER-1, DELAY-1 and 6, CHORUS-3, HARMONY-4, and CORE-6 (the output ceiling in Delay, DS, Exciter, Gate and Kicker). CORE-8 and the smoothing fixes (DS-11, LIMIT-7, DELAY-1 and 6), EXCITER-1, CHORUS-3 and HARMONY-4 only change the sound at a switch, while a control moves or while bypassed, so step 1 will most likely settle them; CORE-6 changes it only where the ceiling limits; GATE-2, GATE-3, COMP-5, MULTICOMP-9 and LIMIT-4 are the ones most likely to need ears.
