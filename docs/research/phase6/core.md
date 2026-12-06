# fancy-core: Phase 6 DSP review of the shared library

Code read: `fancy-core/include/fancy/dsp/*.h`, `fancy-core/src/{FancyProcessor,SwitchedOversampler,MatchedFilters,Analyzer,LinearCrossover,DeEsser}.cpp`, `fancy-core/include/fancy/plugin/FancyProcessor.h`, `fancy-core/include/fancy/Decibels.h`. Usage was mapped with grep over `plugins/`. Line numbers are for the files on 29 November 2026. Python checks ran in a scratch folder outside the repo. Cross-plugin findings from `comp.md`, `delay.md`, `eq.md`, `harmony.md` and `verb.md` were checked in the code and are collected here as P6-CORE items. Section 4 compares against open-source DSP libraries instead of plugins, as the brief allows for this file.

## 1. What ours does

| Block | Where | Used by | Cost, latency |
|---|---|---|---|
| `Smoother`: one-pole, snaps when within 1e-9 (absolute) of the target | `Smoother.h:34-45` | all 17 (DS and DS-Mini through `DeEsser`) | one compare a sample when settled; 20-30 time constants to settle (0.41 s for a 20 ms smoother, 0 to 1); **never settles for large targets** (section 5) |
| `Svf`: TPT state-variable filter (Simper), `tan` per coefficient set | `Svf.h:8-54` | 13 plugins | 3 mul-add pairs a tick |
| `DetectorFilter`: HP then LP SVF, each blended in, then one-pole mean square and `10 log10` | `Detector.h:13-43` | Comp, Gate, TS | 2 SVF ticks and 1 `log10` a sample, even with both cuts off |
| `Compression.h`: soft-knee gain computer, branching follower (Hold, Auto, Linear), Optical follower | `Compression.h:18-44`, `:81-122`, `:130-191` | Comp, MultiComp, FIR, DS via `DeEsser` | Optical: 1 `exp` a sample (`:171`, `:178`) |
| `TruePeakLimiter`: sliding minimum (monotonic queue), release, 1-3 box averages, 16/32-tap 4x/8x windowed-sinc peak check, clamp | `TruePeakLimiter.h:180-250`, `:453-489` | Comp, MultiComp, Limit; through `OutputCeiling` Delay, DS, Exciter, Gate, Kicker | latency window + taps/2: 104 samples at 48 kHz by default (`:82-84`, `:377`); the interpolator is most of Limit's 3.6 % (`docs/progress-archive.md:69`) |
| `OutputCeiling`: the limiter above at default settings, scaled by the ceiling | `OutputCeiling.h:15-58` | Delay, DS, Exciter, Gate, Kicker | latency only while on (`:377`) |
| `WetDucker`, `WetGate`: peak detector, gain in dB | `WetDynamics.h:13-108` | Verb (Room has its own copy, `RoomDsp.cpp:1035`) | `log10` + `pow` a sample while ducking is on; `log10` a sample while the gate is on |
| `ComplexFft`: SSE Stockham radix-4 on x64, `juce::dsp::FFT` (vDSP) on the Mac and below order 6 | `ComplexFft.h:33-261` | EQ (spectral), Verb (Freeze), Harmony via `RealFft` | 4.4 x JUCE's fallback at 4096 points on Windows (`docs/verb.md:689`); interleave/deinterleave pass each way (`:100`, `:115`) |
| `RealFft`: N reals as N/2 complex, split after | `RealFft.h:21-98` | Harmony | about half a complex FFT of N |
| `StftFrames`: rings, sqrt-Hann windows, frame timing; single-channel path on `juce::dsp::FFT`, paired path on `ComplexFft` | `StftFrames.h:37-366` | FIR (single path), EQ (paired path) | latency frame (or frame/2 low-latency) + extra |
| `LinearCrossover`: linear-phase bands, uniformly partitioned overlap-save (8 partitions), `juce::dsp::FFT` | `LinearCrossover.h:19-80`, `LinearCrossover.cpp:220-292` | MultiComp | latency partition + (length-1)/2 = 2559 at 48 kHz |
| `MinPhaseCrossover`: Linkwitz-Riley from Butterworth SVFs, all-pass compensation | `MinPhaseCrossover.h:110-200` | MultiComp, Gate, Limit | 4 (LR24) or 8 (LR48) SVF ticks per crossover per channel, plus all-passes; `exp` + 1-2 `tan` a sample per moving crossover |
| `MatchedFilters`: Vicanek matched sections | `MatchedFilters.cpp` | Comp, EQ, Room, Verb | design only, every 16 samples while moving |
| `Saturation.h`: curves with antiderivatives, first-order ADAA | `Saturation.h:31-228` | Comp, EQ, Exciter, Sature | `sqrt` per curve; Fold `sin` |
| `PitchShifter`: two-head grain shifter, 4th-order anti-alias low-pass, correlation match per grain | `PitchShifter.h:32-364` | Delay, Room, Verb | latency 1248 samples at 48 kHz (`:50`); about 9000 reads in one burst a grain (`:299-344`) |
| `SwitchedOversampler`: JUCE half-band FIR or IIR, click-free switch | `SwitchedOversampler.cpp:95-209` | Exciter, Kicker, Sature (Comp, EQ, Limit, TS use `juce::dsp::Oversampling` directly) | Exciter 69 samples at defaults (`docs/measurements/bench.txt:6`) |
| `DeEsser` | `DeEsser.cpp:420-715` | DS, DS-Mini | about 10 transcendental calls a sample at defaults (section 3); DS 0.53 % = 1.29-1.51 x Comp (`docs/measurements/ds.txt:2-3`) |
| `LoudnessMeter`, `TruePeakMeter` (24 taps, 4x) | `LoudnessMeter.h:296-360` | Limit | `%` a sample |
| `Analyzer` (UI thread, `juce::dsp::FFT`, dB smoothing) | `Analyzer.cpp:90-119` | EQ, FIR, MultiComp | not on the audio thread |
| `CompareStage`: 1 MB input delay, two K-weighted loudness meters | `CompareStage.h:129-271` | all 17 | runs only while an editor is open or Compare is on |
| `FancyProcessor`: processBlock = compare push, `processAudio`, compare; state with a global `stateVersion = 4`; tail 0 | `FancyProcessor.h:26`, `:40`; `FancyProcessor.cpp:33-42`, `:267-334` | all 17 | |

Every plugin's `processAudio` sets `juce::ScopedNoDenormals` (18 sites, grep), but `CompareStage` runs outside it (`FancyProcessor.cpp:39`, `:41`).

## 2. Usual and best methods

| Block | Ours | Usual method | Best known method | Verdict | Source |
|---|---|---|---|---|---|
| Parameter smoothing | one-pole, absolute 1e-9 snap | one-pole, or a linear ramp over a fixed number of steps (JUCE `SmoothedValue`) | a ramp or one-pole that reaches the target exactly in bounded time, with a block-level "is smoothing" flag and block API (`skip`, `applyGain`; chowdsp `SmoothedBufferValue`) | **should change** (bug and API) | [1], [2] |
| SVF | TPT, double | biquad | TPT SVF | best | [3] |
| Detector level | one-pole mean square, `log10` per sample | same | same; skip the cut filters while blended out | fine | [4] |
| Look-ahead limiter | min-hold + box stack, windowed-sinc peak check | peak hold + smoothing | same design (Signalsmith); Signalsmith's box sum resets its running sum to avoid drift; ours drifts about 1e-13 in 10 minutes (modelled), harmless | best | [5], [6] |
| True-peak check in `OutputCeiling` | 16 taps, 4x, no aligned sample check, no margin | BS.1770 4x, 48 taps | Limit's own settings: 32 taps, 8x, aligned check, 0.05 dB margin | **should change** | [7], `LimitDsp.cpp:42-61` |
| FFT on Windows | own SSE `ComplexFft` for some paths; JUCE's scalar fallback for the rest | a SIMD library (pffft, IPP, FFTW) | SIMD FFT with an unordered (internal-layout) spectrum and a fused multiply-accumulate for convolution (pffft `zconvolve_accumulate`) | **should change** | [8], [9] |
| Partitioned convolution | three separate implementations (EQ `LinearPhase.cpp`, Verb `Convolver.cpp`, core `LinearCrossover`), interleaved complex MACs | UPOLS | one shared UPOLS on a SIMD FFT with split-complex spectra | **should change** | [8], [10] |
| Linkwitz-Riley crossover | separate LP and HP cascades | two cascaded Butterworths per path | same, sharing the first stage (the same filter on the same input) | **should change** (bit-exact) | [11] |
| Half-band oversampling | JUCE FIR equiripple / polyphase IIR, scalar (inferred) | the same | SIMD polyphase IIR (HIIR) or SIMD FIR | fine; low-priority change | [12], [13] |
| ADAA | first order, threshold 1e-6, double | same | first order + 2x oversampling, or second order | best for cost | [14] |
| Pitch shifter | two heads, pre-filter, WSOLA-style match | plain two heads | ours; the match could be SIMD | best | `delay.md` |
| Denormals | FTZ/DAZ in every `processAudio` | same | also on worker threads and wrapper code | fine (two gaps, section 5) | [15] |
| Tail reporting | 0 by default (`FancyProcessor.h:40`) | the effect's real tail; infinity while it rings forever | same | **should change** | [16] |
| Versioning of engine changes | one suite-wide `stateVersion`; old paths chosen by hidden parameters (Delay `satCurve`, `DelayProcessor.cpp:200-202`) | a version number in the state | a per-plugin DSP revision in the state, read at load, current for new instances | **should change** (enabler) | |

**Smoother.** The snap test is absolute (`Smoother.h:40`). For targets above a few thousand, the step `(target - current) * coefficient` falls below half an ulp of `current` before the gap reaches 1e-9, so `current` stops moving and never equals `target`. A Python model of the exact arithmetic: 0 to 20000 at 20 ms, 48 kHz, stops 1.7e-9 short for ever; 0 to 10000 sticks at 30 ms (48 kHz) and at 20 ms (384 kHz); 0 to 9600 sticks at 40 ms (48 kHz). Values that stay below about 4000 settle. Affected today: Harmony's cut frequencies in Hz with 30 ms (`HarmonyDsp.cpp:255-256`, `:1412-1413`; High cut default 12 kHz, `HarmonyProcessor.cpp:130`) and Verb's pre-delay in samples with 40 ms (`VerbDsp.cpp:51`, `:204-206`; 200 ms = 9600 samples). The audible effect is nil (a 1e-9 offset), but `isSettled()` stays false, which would defeat any settled fast path built on it (P6-COMP-3, P6-DELAY-3). The fix (snap when a step makes no progress) only changes smoothers that are stuck today, because a step without progress repeats for ever. Even when it works, the 1e-9 test takes 20-30 time constants, so coefficient work "while moving" lasts 0.4-0.9 s after every change.

**FFT.** On Windows without IPP, JUCE uses its own scalar FFT, which takes a spin lock in `perform`, and whose real-only transforms take scratch from `alloca` below 256 KB and from the **heap** above it: size 32768 and up [9] (checked on the pinned tag `8.0.17-security`). Paths on it: `StftFrames::analyse/synthesise/synthesiseUnwindowed` (`StftFrames.h:215`, `:221`, `:298`; FIR), `LinearCrossover` (`LinearCrossover.cpp:48`, `:241`, `:260`; MultiComp), EQ's linear phase and Verb's convolver and Freeze (plugin code, already in `eq.md` and `verb.md`). Section 6 proposes one shared convolution path on `ComplexFft`/`RealFft`.

**Crossover.** In `MinPhaseCrossover::process` the low and high paths both start with `rest` through stage 0 with the same coefficients (`MinPhaseCrossover.h:138-146`), and both states are reset together (`:55-71`). Their states are therefore identical for ever: one tick can serve both (`.low` and `.high` of the same tick). Bit-exact.

**Output ceiling.** `OutputCeiling` prepares the limiter with default settings (`OutputCeiling.h:369-372`): 16 taps, 4x, no aligned sample check, aims at exactly the ceiling. Limit's own code notes that "16 lets the dense test mix through by up to 0.2 dB" (`LimitDsp.cpp:60`), and `comp.md` modelled 0.05-0.14 dBTP overs at Comp's (identical) settings. The five plugins label this control "dBTP" (e.g. `DelayProcessor.cpp:206-213`).

**Real-only FFT scratch on the heap (should change, real-time rule).** Soul FIR offers frames up to 32768 (`plugins/fir/src/FirShared.h:39`), and its single-channel path calls `performRealOnlyForwardTransform` / `performRealOnlyInverseTransform` on `juce::dsp::FFT` (`StftFrames.h:215`, `:221`, `:298`). On Windows that is JUCE's fallback engine, whose scratch for 32768 points is taken from the heap, on the audio thread, every frame. That breaks §4 rule 1 (no allocation on the audio thread) at FIR's largest size. It is the strongest reason for P6-CORE-3.

**Tail (should change).** `FancyProcessor` returns 0 (`FancyProcessor.h:40`). Delay, Room and Verb override it (`DelayProcessor.h:22`, `RoomProcessor.cpp:257`, `VerbProcessor.cpp:528`); Chorus and Harmony don't, and both ring past the input (Harmony: `harmony.md` P6-HARMONY-6). A host that trusts the tail cuts the end of an offline render or suspends the plugin early.

**Versioning (should change, enabler).** Every "changes output" item in Phase 6 needs the old path for saved projects. Today one suite-wide `stateVersion = 4` (`FancyProcessor.h:26`, written at `FancyProcessor.cpp:52`) is shared by seventeen plugins, and old paths have been chosen by hidden parameters before (Delay `satCurve`). Phase 6 will add dozens of such switches. A per-plugin integer "DSP revision", stored in the state, read at load (missing means 0, the v1.7.4 engine) and set to the newest for new instances, lets each plugin's DSP branch on one number instead of a hidden parameter per change. It must be added before any output-changing item ships.

## 3. Performance

| # | Hot spot | Where | Estimated gain | Output |
|---|---|---|---|---|
| a | `MinPhaseCrossover`: the low and high paths tick identical stage-0 filters | `MinPhaseCrossover.h:138-146` | one SVF tick per split per channel: 20 % of a 4-band LR 24 split; MultiComp, Gate (2-3 bands), Limit (2-4 bands) | bit-exact |
| b | `TruePeakLimiter`: per-sample integer `%` (about 11 sites) and a scalar interpolator | `TruePeakLimiter.h:184-495`; details in `limit.md` §3 a-d | the largest single CPU item in the suite: most of Limit's True peak cost, and every plugin with an output ceiling | bit-exact |
| c | `DetectorFilter` ticks both SVFs while both cuts are blended out | `Detector.h:23-40` | 2 SVF ticks per channel per sample in Comp, Gate, TS at defaults | bit-exact while off (see P6-COMP-3 for the switch-on case) |
| d | `WetDucker::process`: `log10` and `pow` every sample while Duck is on, even when the envelope is settled at a value | `WetDynamics.h:35-49` | while the wet level sits under `noneDb` (−50 dB) the wanted value is exactly 0: compare `peak` with `10^(noneDb/20)` and skip the `log10`; once the envelope is 0, `pow` is skipped already (`:39-40`) | bit-exact |
| e | `WetGate::process`: `log10` every sample while the gate is on | `WetDynamics.h:85` | compare `level` against a cached `10^(threshold/20)` | bit-exact if the cached threshold is the smallest double whose `log10` passes (bisection once per threshold change, as `gate.md` proposes) |
| f | `Smoother`: settles 20-30 time constants after a change, and some never settle | `Smoother.h:38-42` | fixes the stuck ones; every settled fast path in Phase 6 (P6-COMP-3, P6-DELAY-3, P6-EQ-2, P6-MULTICOMP-11) depends on `isSettled()` becoming true | bit-exact where it settles today; ≤ 2e-9 change where it is stuck |
| g | `CompareStage` runs outside `ScopedNoDenormals` | `FancyProcessor.cpp:39`, `:41` | its K-weighting biquads decay into denormals in silence while the editor is open: CPU spikes on hosts that don't set FTZ themselves | changes only denormal-sized values (the compare path's meters and the matched gain), so audibly bit-exact; strictly, mark as changes output while Compare is on |
| h | `juce::dsp::FFT` on Windows: scalar, spin lock in `perform`, heap at 32768 | §2 | `ComplexFft` measured 4.4x JUCE's fallback at 4096 (`docs/verb.md:689`); one shared path serves FIR, EQ, Verb and MultiComp | changes output (rounding) on Windows; bit-exact on the Mac (vDSP stays) |
| i | `ComplexFft`: one interleave and one de-interleave pass per transform | `ComplexFft.h:100`, `:115` | split-complex spectra kept between transforms in the convolution path avoid both passes; about 10-15 % of a transform (inferred from the pass count) | bit-exact if the arithmetic is unchanged |
| j | `LoudnessMeter` / `TruePeakMeter`: `%` per sample | `LoudnessMeter.h:296-360` | small | bit-exact |
| k | `SwitchedOversampler` and direct `juce::dsp::Oversampling`: JUCE's polyphase IIR half-bands run one channel and one sample at a time (inferred from JUCE's source) | `SwitchedOversampler.cpp:95-209` | HIIR's SSE2 polyphase IIR does 2-4 channels per instruction [12]; an estimated 2x on the oversampler, which is 20-40 % of Exciter, Kicker and Sature at defaults (to measure) | changes output (different filters): old path kept |

Already good: `Svf` is the TPT form in double; `MatchedFilters` designs only while moving, every 16 samples; `Saturation.h` ADAA falls back to the direct curve under 1e-6, avoiding the 0/0; `PitchShifter`'s anti-alias filter is cheap; the Analyzer is on the UI thread; `CompareStage` costs nothing while closed.

## 4. Comparable open-source libraries

Instead of plugins (brief: allowed for this file), the shared blocks were compared with the open-source libraries plugin developers most often build on.

| Library | What it does better | Ours |
|---|---|---|
| JUCE `dsp` (our base) | `SmoothedValue` ramps reach the target in a fixed number of steps and expose `isSmoothing()` and `skip(n)` [1] | **worse** on settling: our one-pole is smoother to the ear, but its settle test is absolute (P6-CORE-2); we could keep the one-pole and add a block `skip` |
| chowdsp_utils | `SmoothedBufferValue` fills a buffer per block and reports whether it was smoothing, so a block either takes a constant or a ramp [2] | **worse**: our per-sample `next()` is called in every inner loop |
| Signalsmith DSP / Signalsmith limiter | box-sum resets to avoid drift; the same peak-hold limiter design [5], [6] | equal (drift modelled harmless) |
| pffft | SIMD real and complex FFT, unordered spectra, `zconvolve_accumulate` for partitioned convolution [8] | **worse** where JUCE's fallback is used (P6-CORE-3); `ComplexFft` is close to it for complex transforms. Using pffft itself would be a new dependency (approval) |
| HIIR (Laurent de Soras) | SIMD polyphase IIR half-band oversampling, 2-4 channels per instruction [12] | **worse** (P6-CORE-11, optional); new dependency if used as is (WTFPL licence), or written in our code |
| LSP plugins (dsp-units) | one shared crossover and dynamic-filter engine across all its dynamics plugins | equal: `MinPhaseCrossover` is shared by three plugins |

## 5. Common mistakes

| Mistake | Why it matters | Ours | Source |
|---|---|---|---|
| Smoother whose "settled" test is absolute, so large values never settle | fast paths never engage; CPU stays high | **MISTAKE** `Smoother.h:40` | model §2 |
| Allocation inside an FFT call on the audio thread | dropouts | **MISTAKE** at FIR 32768 on Windows: `StftFrames.h:215`, `:221`, `:298` | [9] |
| Locks on the audio thread | priority inversion | **MISTAKE** (mild): JUCE's fallback FFT spin lock in `perform` | [9] |
| FTZ/DAZ only in the main process call, not in wrapper code or workers | denormal CPU spikes | **MISTAKE** `FancyProcessor.cpp:39`, `:41` (Compare); Verb's worker (`verb.md` P6-VERB-3) | [15] |
| Tail reported as 0 for effects that ring | truncated offline renders | **MISTAKE** for Chorus and Harmony (`FancyProcessor.h:40`) | [16] |
| Linkwitz-Riley without all-pass compensation | notches in the sum | OK: `MinPhaseCrossover.h:148-165` | [11] |
| Biquad coefficients modulated without care | zipper, instability | OK: TPT SVF | [3] |
| "True peak" limiter at 4x with 16 taps, aiming exactly at the ceiling | 0.05-0.2 dB overs on a control labelled dBTP | **MISTAKE** `OutputCeiling.h:369-372` | [7], `LimitDsp.cpp:60` |
| ADAA dividing by a near-zero difference | noise bursts | OK: 1e-6 fallback in `Saturation.h` | [14] |
| Pitch-shifter grain switch with no anti-alias pre-filter | aliasing on upward shifts | OK: 4th-order low-pass (`PitchShifter.h`) | `delay.md` |
| State without a version | old projects break silently | OK, but one version for all plugins (§2) | |

## 6. Proposed Phase 6 items

**P6-CORE-1. A per-plugin DSP revision in the state.** Kind: correctness (enabler). Priority: **high, first**. Effort: S. **Bit-exact** (no audio change). No parameter visible; the state format grows by one property, read with a default of 0. Each plugin's DSP gets `dspRevision`; new instances take the newest; loading a state without it means the v1.7.4 engine. Every "changes output" item in `phase6.md` branches on it. Test: a v1.7.4 state of each plugin loads with revision 0 and renders bit-identical; a new instance saves the newest revision; the legacy-state tests still pass.

*As built* (30 November 2026): `FancyProcessor` takes the plugin's newest revision as a constructor argument (`latestRevision`, default 0: every plugin is at 0 until its first sound-changing item), keeps the instance's in an atomic (`getDspRevision()`, readable on the audio thread) and saves it as the state's `dspRevision` attribute; `stateVersion` is 5. Only `setStateInformation` sets it, before the parameters, so `stateApplied()` sees it: missing, negative or unreadable is 0, above the newest is the newest (a project from a newer build). `applyState` drops the attribute from the value tree, so presets, A/B slots, undo and Compare never carry or change it. A plugin that bumps its revision branches on `getDspRevision()` and keeps a legacy render test for every older revision. Tests: `tests/DspRevisionTests.cpp` (a test plugin at revision 3: new instances, v1.7.4 states, odd values, damaged states, presets and A/B) and, in `tests/HostTests.cpp`, every plugin saves its revision and loads a v1.7.4 state as 0.

**P6-CORE-2. `Smoother`: settle when a step makes no progress, and a block API.** Kind: correctness and performance. Priority: high. Effort: S. **Bit-exact** for every smoother that settles today; the stuck ones (Harmony's cut frequencies, Verb's pre-delay) land on their target, a change of under 2e-9. No approval. Add `if (current == previous) current = target;` and a `skip(n)` / "smoothing in this block" query so loops can take a settled fast path per block. Test: the model's cases (0 to 20000 at 20 ms, 0 to 10000 at 30 ms at 48 and 384 kHz) settle; every legacy render identical.

*As built* (30 November 2026): `next()` lands on the target when a step leaves the value unchanged (a smoother that still moves is untouched); `skip(n)`, `isSmoothing()` and `getTarget()` added. A stuck smoother stopped under one double spacing over its coefficient from the target, and now lands on it: 1.7e-9 at 48 kHz and 1.4e-8 at 384 kHz for the model's 0 to 20000 at 20 ms, up to about 1e-7 for 200 ms at 384 kHz. Since each plugin's legacy copies use the same header, Verb's pre-delay and Harmony's cuts move by that much in saved projects too, as the plan accepted. Test: `tests/CoreSpeedTests.cpp` against the v1.7.4 `next()`.

**P6-CORE-3. One convolution and STFT path on the suite's own FFT.** Kind: performance and real-time correctness. Priority: high. Effort: L. **Changes output** on Windows by float rounding (old paths kept through P6-CORE-1); bit-exact on the Mac if vDSP stays behind it. No new dependency. A uniformly partitioned overlap-save engine on `ComplexFft` / `RealFft`, with split-complex spectra and no scratch allocation, used by Verb's convolver (P6-VERB-1), EQ's linear phase (P6-EQ-5), `LinearCrossover` (P6-MULTICOMP-8) and `StftFrames`' single-channel path (FIR). Fixes the heap allocation at 32768 and the spin lock. Test: each user nulls against today's output below −120 dB; an allocation-counting test around FIR's process at 32768; CPU rows of the four plugins.

**P6-CORE-4. Shared stage 0 in `MinPhaseCrossover`.** Kind: performance. Priority: high. Effort: S. **Bit-exact.** No approval. (= P6-MULTICOMP-3.) Test: crossover tests and the legacy renders of MultiComp, Gate and Limit, bit-identical.

*As built* (30 November 2026): the low path's first stage gives both outputs; `highs[j][0]` is unused, and the section index has no `%`. Test: `tests/CoreSpeedTests.cpp` against a frozen v1.7.4 copy (`tests/LegacyMinPhaseCrossoverV174.h`), 2 to 8 bands, mixed slopes, moving frequencies, to the bit (the plugins' legacy renders share the header, so they can't catch a change).

**P6-CORE-5. `TruePeakLimiter`: no `%`, phases computed together.** Kind: performance. Priority: high. Effort: S. **Bit-exact.** No approval. (= P6-COMP-2, P6-COMP-4, P6-LIMIT-2, P6-LIMIT-5: one change.) Test: limiter bit-identity tests; CPU rows of Limit, Comp, MultiComp.

*As built* (30 November 2026): no `%` in the limiter (history, delay, gain delay, sliding minimum, moving average); the centred sample is read from the doubled history with no wrap; the 16- or 32-sample scan is replaced by a per-channel count of consecutive quiet samples (the same test, sample by sample); every phase is computed in one pass over a tap-major copy of the taps (padded to 1, 2, 4 or 8 phases, each sum in the old order); `pow` is skipped when a channel's gain already equals the linked gain (`pow (1, x)` is exactly 1). Test: `tests/CoreSpeedTests.cpp` against a frozen v1.7.4 copy (`tests/LegacyTruePeakLimiterV174.h`), sixteen settings sets with a change mid-stream, to the bit. CPU (Windows, run 46415013497 against 46397651319; the runners differed, Comp at its defaults 0.36 % against 0.64 %, so as ratios to Comp): Limit 4x with true peak 7.13 to 6.21 x Comp (−13 %), oversampling off 4.39 to 3.77 (−14 %), 8x 10.55 to 9.75 (−8 %), True peak off 3.98 to 4.22 (no gain: the interpolation was already skipped there, so this is run noise); Limit's one band at defaults 5.00 to 4.19 (−16 %), its workflow row 3.39 to 2.95. Comp (0.98 to 1.00 x) and MultiComp (workflow 1.99 to 2.20 x, its own rows within noise) show no measurable change: their limiters run idle at the defaults, and CORE-4 saves one filter of the several per crossover.

**P6-CORE-6. `OutputCeiling` at Limit's true-peak settings.** Kind: correctness. Priority: medium. Effort: S. **Changes output** while the ceiling is on (Delay, DS, Exciter, Gate, Kicker); old path kept. No approval. 32 taps, 8x, the aligned sample check and a 0.05 dB margin, as `LimitDsp.cpp:42-61`. Cost: about 0.3-0.4 % more while the ceiling is on and limiting (the guard's cost in `limit.md` §3 a, before P6-CORE-5). Test: Limit's 8x reference meter on the dense test mix through each plugin's ceiling at −1 dBTP: ≤ −1 dBTP + 0.01 dB.

*As built* (1 December 2026, each plugin's **revision 1**: Delay, DS, Exciter, Gate and Kicker): `fancy::dsp::OutputCeiling` has a precise mode, Limit's guard settings (32 taps, 8x, the aligned sample checked, a 1 ms window, 50 ms release), aimed 0.05 dB under the ceiling, then a clip at the ceiling; its latency is the guard's, shorter than before (64 samples at 48 kHz, not 104). Not precise, it's the v1.7.4 limiter to the bit. Each plugin passes `getDspRevision() >= 1`; Kicker gets its first revision for it. Test: `tests/CoreCeilingTests.cpp`: the old path against the v1.7.4 limiter, identical; the dense mix 3 and 12 dB over at 44.1, 48 and 96 kHz, by Limit's independent 8x meter: under the ceiling + 0.1 dB (Limit's own bound), no sample over it. Run 46568724860: v1.7.4's ceiling let the dense mix reach -0.67 to -0.94 dBTP, the precise one -0.93 to -1.03 dBTP.

*A/B step 1* (5 December 2026: FancyBench `revisions`, build of run 46702352700, on the user's eight clips; figures are the difference's worst 400 ms window against the signal, where step 1 of section 5's rule needs −60 dB or lower): Ceiling −1 dB with Output +6 dB (extreme: +12 dB), so the ceiling works all the time: **may be heard** on every clip in all five plugins. Worst window: Delay (Tap 1 Feedback 40 %) −33.9 to −41.4 dB (extreme −30.1 to −33.3), DS −31.4 to −52.3 (−24.7 to −40.1), Kicker −32.5 to −47.4 (−24.1 to −39.8), Exciter and Gate −32.7 to −49.9 (−24.1 to −39.6). Exciter's and Gate's figures are identical, since at Harmonics 0 % and at Range 0 both pass the clip unchanged into the same ceiling. Latency 36 samples shorter in each (96 to 60; Exciter 165 to 129), each render aligned for its own. Level within 0.1 dB. Steps 2 and 3 (`difference.wav`, then ABX) are the user's.

*A/B steps 2 and 3* (6 December 2026, the user, Lacinato ABX, `old.wav` against `new-matched.wav`, 16 trials, 12 or more right = heard): DS on the break, the worst case of the five, standing for all five: 7/16 (p = 0.77), **not heard**, so the improvement ships.

**P6-CORE-7. FTZ/DAZ around the Compare stage.** Kind: correctness. Priority: medium. Effort: S. Changes only denormal-sized values in the compare path. One `juce::ScopedNoDenormals` in `FancyProcessor::processBlock` (`FancyProcessor.cpp:33-42`). Test: Compare on, 60 s of silence after a tone: no CPU rise; every legacy render identical (Compare off).

*As built* (30 November 2026): one `juce::ScopedNoDenormals` at the top of `FancyProcessor::processBlock`.

**P6-CORE-8. Skip the cut filters of `DetectorFilter` while blended out.** Kind: performance. Priority: medium. Effort: S. **Bit-exact** while off; resets the state at switch-on (changes output then, through P6-CORE-1). (= P6-COMP-3's cut part; also Gate and TS.) Test: legacy renders; a Highpass switch-on mid-file without a click.

*Moved to step 3* (30 November 2026): skipping the cuts leaves their state stale, so a cut switched on later sounds different from v1.7.4. It needs each plugin's DSP revision, so it goes with P6-COMP-3 and the Gate and TS items, as a *changes* item for new instances.

*As built in Comp* (30 November 2026, Comp's revision 1): a cut whose blend is exactly 0 doesn't run (`CompDsp::filterCutsResting`), and when its blend leaves 0 its sections (the 12 dB/oct one and the steeper ones) are reset in both channels first, as the EQ bands already did. At Comp's defaults both cuts are off, so a new instance runs neither. Revision 0 keeps them running. `DetectorFilter` itself is unchanged, for Gate and TS to do the same with their own revisions. Test: `tests/CompP6Tests.cpp`, Highpass from off to 1 kHz mid-file through Preview filter on a 60 Hz and a 100 Hz sine at 12, 24 and 48 dB/oct: identical to revision 0 before the switch, different after, and its largest sample step in the 50 ms after the switch at most 1.2 times the one before (the Python model gives 1.000 from rest, against up to 1.13 for the old running state).

*A/B step 1* (5 December 2026: FancyBench `revisions`, build of run 46702352700, on the user's eight clips; figures are the difference's worst 400 ms window against the signal, where step 1 of section 5's rule needs −60 dB or lower): Comp, Feedback detection and Auto make-up off. Highpass jumping 20 to 200 Hz every 2 s: inaudible on seven clips (bit-identical on three); the drum loop's worst window is −57.8 dB, 2.2 dB short. Ratio 8:1 with Highpass jumping 20 to 500 Hz every 0.5 s: inaudible on six; the drum loop −38.4 dB and the bass −39.1 dB. Level unchanged (0.013 dB at most). Gate's and TS's CORE-8 pass on every clip (their notes). Steps 2 and 3 (`difference.wav`, then ABX) are the user's.

*A/B steps 2 and 3* (6 December 2026, the user, Lacinato ABX, `old.wav` against `new-matched.wav`, 16 trials, 12 or more right = heard): Comp on the drum loop: 10/16 (p = 0.23), **not heard**, so the improvement ships.

**P6-CORE-9. Report the tail in every plugin that rings.** Kind: correctness. Priority: low. Effort: S. **Bit-exact.** No approval. Chorus (its longest delay plus feedback decay) and Harmony (P6-HARMONY-6); Delay's and Verb's infinite cases are P6-DELAY-10 and P6-VERB-4. Test: `getTailLengthSeconds` > 0 for both; an offline render in the host harness keeps the tail.

*As built* (1 December 2026), the finite tails: Chorus (P6-CHORUS-1) and Harmony (P6-HARMONY-6). Delay's and Verb's infinite cases wait for a decision on AU (`docs/research/phase6/delay.md`, P6-DELAY-10).

**P6-CORE-10. `WetDucker` and `WetGate` without per-sample `log10` while idle.** Kind: performance. Priority: low. Effort: S. **Bit-exact** (§3 d, e). Test: Verb legacy renders with Duck and Gate on.

*As built* (30 November 2026): `smallestLevelOverDb` finds, by bisection over the doubles, the smallest level whose dB value passes a threshold, so a level compare is the dB test to the bit. The ducker skips `log10` under −50 dB and `pow` at an envelope of 0; the gate finds the level again only when its threshold moves. Test: `tests/CoreSpeedTests.cpp` against the v1.7.4 code, including levels one double either side of each edge.

**P6-CORE-11. SIMD polyphase IIR oversampling.** Kind: performance. Priority: low. Effort: M. **Changes output** (different half-band filters); old path kept through P6-CORE-1. A new dependency if HIIR is used as is (approval), none if written in `fancy-core` from the published design [12]. Measure first: the oversampler's share of Exciter, Kicker and Sature. Test: same stop-band (−100 dB) and pass-band ripple as today's; CPU rows.

## 7. Sources

1. JUCE `SmoothedValue`: https://docs.juce.com/master/classjuce_1_1SmoothedValue.html
2. chowdsp_utils, `SmoothedBufferValue`: https://github.com/Chowdhury-DSP/chowdsp_utils
3. A. Simper (Cytomic), "Linear trapezoidal integrated SVF": https://cytomic.com/files/dsp/SvfLinearTrapOptimised2.pdf
4. D. Giannoulis, M. Massberg, J. D. Reiss, "Digital Dynamic Range Compressor Design: A Tutorial and Analysis", JAES 60(6), 2012: https://www.eecs.qmul.ac.uk/~josh/documents/2012/GiannoulisMassbergReiss-dynamicrangecompression-JAES2012.pdf
5. G. Luff (Signalsmith Audio), "Designing a straightforward limiter": https://signalsmith-audio.co.uk/writing/2022/limiter/
6. Signalsmith DSP library: https://github.com/Signalsmith-Audio/dsp
7. ITU-R BS.1770, Annex 2 (true peak): https://www.itu.int/rec/R-REC-BS.1770
8. pffft (J. Pommier; Marton Danoczy's fork): https://bitbucket.org/jpommier/pffft and https://github.com/marton78/pffft
9. JUCE `juce_FFT.cpp` (fallback engine, spin lock, real-only scratch), tag `8.0.17-security`: https://github.com/juce-framework/JUCE/blob/master/modules/juce_dsp/frequency/juce_FFT.cpp
10. F. Wefers, "Partitioned convolution algorithms for real-time auralization", PhD thesis, RWTH Aachen, 2015: https://publications.rwth-aachen.de/record/466561
11. Rane note 160, "Linkwitz-Riley crossovers": https://www.fullcompass.com/common/files/539-LinkwitzRileyCrossovers.pdf ; KVR, "Splitting bands with Linkwitz-Riley": https://www.kvraudio.com/forum/viewtopic.php?p=7015649
12. L. de Soras, HIIR (SIMD polyphase IIR half-band filters): http://ldesoras.free.fr/prod.html#src_hiir
13. JUCE `dsp::Oversampling`: https://docs.juce.com/master/classjuce_1_1dsp_1_1Oversampling.html
14. J. Parker, V. Zavalishin, E. Le Bivic, "Reducing the aliasing of nonlinear waveshaping using continuous-time convolution", DAFx 2016: https://www.dafx.de/paper-archive/2016/dafxpapers/20-DAFx-16_paper_41-PN.pdf
15. Intel, "Denormals and FTZ/DAZ": https://www.intel.com/content/www/us/en/docs/cpp-compiler/developer-guide-reference/2021-8/set-the-ftz-and-daz-flags.html
16. Steinberg VST 3 developer portal, `getTailSamples`: https://steinbergmedia.github.io/vst3_dev_portal/pages/Technical+Documentation/Change+History/3.0.0/IAudioProcessor.html
