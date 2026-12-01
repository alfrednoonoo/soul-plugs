# Soul Sature: Phase 6 DSP review

Code read: `plugins/sature/src/SatureDsp.cpp` and `.h`, `SatureProcessor.cpp`, and from `fancy-core`: `Saturation.h` (curves, antiderivatives, `Curve`, `Adaa`, `TapeLoss`, `Tilt`), `SwitchedOversampler.cpp`, `Svf.h`, `Smoother.h`. Design note: `docs/sature.md` (signal path with the matched path, Decisions 1-7, "As built", Wave 2 outer bands, Wave 2 items 35-39). CPU and aliasing: `docs/measurements/sature.txt` (run 45435263183: defaults, 4x minimum phase, 1.778 % = 2.37x Comp; 4x linear 4.303 %; Off 0.276 %; 8x 3.413 %; 4x with Low and High 2.516 %. Aliasing: Clip, Drive 24, 10 kHz at −6 dBFS, 44.1 kHz: −56.3 dBFS at 4x). Model: `docs/research/sature-alias-model.py`. Earlier research: market report (Sature wasn't in it; `docs/research/new-plugins-features.md` and `docs/enhancements.md` §13, items 1, 3, 4, 5, 7 and 8 built; 2 and 6 are Wave 3 or later).

## 1. What ours does

The plugin adds `added = saturated(mid) − mid` to a **matched path** (the input through the same up/down filters and the ADAA's half-sample lag), so the bands outside Low and High pass exactly and Wet/Dry sum flat with any oversampling filter (`docs/sature.md` "Signal path").

| # | Block | Where | Cost / latency |
|---|---|---|---|
| 1 | Per input sample: settings (curve blend for the Type fade, Character, Offset, Drive gain, Tape loss amount, Tone tilt coefficients, auto-gain table lookups) computed only while a smoother moves, otherwise copied from a cache | `SatureDsp.cpp:511-587` | a `pow` (`dbToGain`) and table reads per sample only while moving |
| 2 | Outer bands' Drive and auto gain per sample, only while running | `:595-616` | |
| 3 | Input: sanitise, dry delay, Input trim; Mid/Side (item 39); Pre cuts (item 37, only while on) | `:617-667` | `%` per sample (`:617`) |
| 4 | The band split: 48 dB/oct Butterworth high-pass at Low and low-pass at High (four SVF sections each), crossfaded at Off; outer bands' complementary 48 dB/oct splits (only while running) | `:669-717` | 0 sections at defaults (Low and High Off) |
| 5 | **Oversampled path** (default 4x, minimum phase): two oversamplers per channel, one for the matched input and one for the mid band. Mid: up, × Drive, shaper with first-order ADAA (`Adaa::process`: one antiderivative and one division per oversampled sample; the soft curves cost one `sqrt`), Tape HF loss (one-pole), Tone tilt (first-order), × auto gain, minus the two-sample average (the ADAA's linear part), down. Matched: up, a 4-tap Lagrange half-sample delay (8 taps at 2x), down | `:731-734`, `:840-1000`; `Saturation.h:199-221` | 4x minimum phase: 6 samples latency; the oversamplers and shaper are most of 1.78 % |
| 6 | Off: the curve without ADAA (flat, exact, zero latency) | `processBaseRate` | Off 0.276 % |
| 7 | Mix: added (+ outer bands' added × Mix), back from M/S, Channels fade, Post cuts, Spread (item 38: the harmonics' 90° all-pass pair, `cos` and `sin` of the angle **every sample**), DC filter on the added part, Listen, Wet/Dry/Output, bypass, switch fade | `:737-830` | `%` per sample (`:746`); `cos` + `sin` per sample while Spread runs |

`ScopedNoDenormals` in `processAudio` (`core.md` grep). Latency 6/6/7 samples (minimum phase) or 57/69/74 (linear) at 2x/4x/8x, 0 at Off (`sature.txt`).

## 2. Usual and best methods

| Block | Ours | Usual method | Best known method | Verdict | Source |
|---|---|---|---|---|---|
| Wet/dry phase with a minimum-phase oversampler | matched path: the dry and the clean part go through the same filters | delay the dry by the rounded latency (combs near the top with minimum phase) | ours: process only the difference and pass everything else through identical filters | best | `docs/sature.md` |
| Band-limited saturation | the band's difference added back, so outer bands are exact whatever the split's phase | crossover with all-pass alignment | ours (no crossover summing problem) | best | |
| Curves | soft (`u/√(1+u²)`), asymmetric Tube, polynomial knees, Diode, Fold, with exact cheap antiderivatives | `tanh` (its antiderivative `log cosh` costs four times as much) | curves with cheap antiderivatives (ours) | best | [1], [2] |
| Aliasing | first-order ADAA inside 4x | 4x-16x oversampling, often no ADAA | ADAA + oversampling; ADAA is worth about 25 dB at 4x (model) | best for the cost; −90 dBFS on the brief's test needs 16x (Decision 7) | [1], [2], `docs/sature.md` |
| Off | no ADAA (the half-sample lag can't be matched at the base rate without dulling the dry) | ADAA at the base rate | ours keeps Off flat and exact; −42 dBFS on the 1 kHz test | fine, documented | `docs/sature.md` "As built" |
| Level compensation | a build-time table per Type, Drive, Character and Tone, measured with BS.1770 on pink noise; never a follower | RMS follower (pumps) or none | a static table (ours) | best | `docs/sature.md` Decision 6 |
| Even harmonics | input bias, `f(bias)` subtracted, DC filter on the added part only | bias + DC blocker on the output | ours (the dry signal keeps its low end) | best | |
| Oversampler | JUCE polyphase IIR (minimum phase) or FIR equiripple (linear), through `SwitchedOversampler` | the same | SIMD polyphase IIR / FIR | fine; speed-up shared with Exciter (`exciter.md` P6-EXCITER-3) | [3] |
| Matched path's cost | a full 4x up/down for the input, linear, with a half-sample delay | | its linear-phase version is an LTI base-rate FIR (the composite's polyphase component), which could replace up + delay + down | **should change** for Linear phase (P6-SATURE-4) | [4] |
| Mono | the right channel processes zeros through both oversamplers | | process the bus's channels | **should change** (P6-SATURE-1) | |

## 3. Performance

| # | Hot spot | Where | Estimated gain | Output |
|---|---|---|---|---|
| a | **Mono bus**: channel 1 reads zeros (`:623`) and runs through both oversamplers, the split, the shaper and the mix; Channels stays Stereo with one channel (`docs/sature.md` item 39) | `:621-717`, `:840-1000` | half of Sature on mono tracks (voice, bass, guitars: the common use) | bit-exact (channel 1 isn't written back for a mono bus) |
| b | Spread: `cos` and `sin` of the angle every sample, though the angle moves only while Spread is smoothed | `:802-804` | 2 transcendental per sample while Spread is on; cache while settled | bit-exact |
| c | The per-sample settings block runs `isSettled` six times and copies a `Curve` (10 doubles) and `TiltCoefficients` per sample even when settled | `:515-527` | a chunk-level "settled" flag and one copy | bit-exact |
| d | `%` with a run-time divisor twice per sample | `:617`, `:746` | | bit-exact |
| e | The oversampled shaper: `Adaa::process` evaluates `curve.integral` with six weight tests per sample, and `curve.shape` with six more on the fallback (`Saturation.h:129-140`), though one Type is active when settled | `Saturation.h:129-140`, `:206-218` | a specialised function per settled Type (one branch per chunk); an estimated 5-10 % of the shaper | bit-exact (zero weights are already skipped by their tests, so only the branches go) |
| f | The matched path: for Linear phase, up (FIR) + Lagrange + down (FIR) per channel at 4x | `processOversampled` | one base-rate FIR equal to the composite's polyphase component, about a quarter of the multiply-adds; Linear phase is 5.73x Comp | changes output (rounding): old path kept |
| g | The oversamplers themselves (JUCE, scalar per channel) | `SwitchedOversampler.cpp` | shared SIMD half-bands (`exciter.md` P6-EXCITER-3, `core.md` P6-CORE-11) | as there |

Already good: settings are cached once smoothers land (`:518-527`); outer bands, cuts, Spread and Mid/Side cost nothing while off; Off runs no oversampler; the antiderivatives are written without cancellation near zero.

## 4. The leaders

Who is most used: 2026 saturation roundups put Soundtoys Decapitator and FabFilter Saturn 2 at the top, with XLN RC-20, SSL X-Saturator / Fusion Vintage Drive and Baby Audio TAIP after them; Softube Saturation Knob and Klanghelm IVGI are the free picks [5], [6], [7]; DAW stock: Ableton Saturator, Logic ChromaGlow.

### Paid

| Plugin | Why most used | What sets it apart | How (documented / inferred) | Ours |
|---|---|---|---|---|
| Soundtoys Decapitator | "best all-round" [5] | five modelled analog styles, Punish, Tone, low and high cuts, Thump, auto | documented [5]. Inferred: circuit-modelled curves with pre/post filters | equal on filters (items 37), Tone, curves; different by design: no hardware models |
| FabFilter Saturn 2 | the multiband pick [5], [6] | up to 6 bands, 28 styles, per-band dynamics, modulation (XLFO, envelope) | documented by FabFilter (not fetched) | equal on bands (3 with the outer bands); **missing**: per-band dynamics and modulation (`enhancements.md` §13 items 2 and 6, Wave 3 or later) |
| XLN RC-20 | in most lists [6] | lo-fi "retro colour": noise, wobble, distortion, space | documented by XLN (not fetched) | not our category |
| SSL X-Saturator / Fusion Vintage Drive | in the lists [6] | console-style drive with density | documented by SSL (not fetched) | equal in kind |
| Baby Audio TAIP | the tape pick [6] | neural-network tape model | documented by Baby Audio (not fetched) | out of scope (no ML) |

### Free and stock

| Plugin | Why most used | What sets it apart | How | Ours |
|---|---|---|---|---|
| Softube Saturation Knob | "best free saturation" [7] | one knob, three bias modes (keep low, neutral, keep high) | documented by Softube (not fetched) | better on control; equal on the idea of keeping lows clean (Low) |
| Klanghelm IVGI | free, more control [7] | asymmetry, response (frequency-dependent drive), "Fluctuation" | documented by Klanghelm (not fetched) | equal on asymmetry; **missing**: the slow random fluctuation of the curve (low item, P6-SATURE-6) |
| Ableton Saturator (stock) | Live's | curves including a waveshaper with parameters, Soft clip, DC, Color EQ | documented by Ableton (not fetched) | equal |

## 5. Common mistakes

| Mistake | Why it matters | Ours | Source |
|---|---|---|---|
| Saturation at the base rate with no anti-aliasing | aliasing | OK: 4x + ADAA by default; Off documented | [1], `sature.txt` |
| ADAA without the near-equal-input fallback | division noise | OK: `adaaThreshold` fallback to the midpoint (`Saturation.h:214-215`) | [2] |
| ADAA's half-sample lag left unmatched in a parallel or band path | combs, residue at Drive 0 | OK: the matched path carries the same lag (Lagrange) | `docs/sature.md` "As built" |
| Antiderivatives with cancellation near zero | noise at low levels | OK: written without it (`Saturation.h:38-42`, Fold's `sin²` form) | |
| Minimum-phase oversampling with a delayed dry | combs near the top | OK: matched path | |
| DC from asymmetric curves on the output | headroom, thumps | OK: `f(bias)` subtracted, DC filter on the added part | |
| Loudness jumps with Drive | unfair comparisons | OK: static auto-gain table (−0.03 to −0.66 LU across Drive, `sature.txt`) | |
| A level follower for auto gain | pumping | OK: none | |
| Curve or Type switches that click | clicks | OK: 20 ms curve blend (antiderivatives blend the same way) | |
| Mono buses processed as stereo | CPU | **MISTAKE** (perf) `SatureDsp.cpp:621-717` | §3 a |
| Non-finite input | stuck states | OK: sanitised (`:624`) | |

## 6. Proposed Phase 6 items

**P6-SATURE-1. Mono buses processed once.** Kind: performance. Priority: high. Effort: S. **Bit-exact.** No approval. §3 a. Expected: about half of Sature on mono tracks (0.9 % saved at the defaults). Test: mono-bus render identical to today's left channel; CPU on a mono bus.

*As built* (1 December 2026, every project): on a mono bus in Stereo the right channel isn't run (input loop, cuts, band split, shapers, both oversamplers' first stage, Spread, the DC filter); in Mid or Side it is, since the mid and side both read it. Test: `tests/SatureP6Tests.cpp` against a frozen v1.7.4 copy (`tests/LegacySatureV174Dsp.*`): four settings sets moving every 0.12 s (all six Types, every oversampling setting, linear and minimum phase, the outer bands, Spread, the cuts Pre and Post, Offset, Channels), mono and stereo, 44.1 and 96 kHz, random blocks, a NaN: identical. CPU (`sature p6 cpu`, run 46568724860 (Windows) and 46564865704 (the Mac runner), 4x) on a mono bus at the defaults: Windows 1.509 % to 1.090 % (−28 %), the Mac runner 2.090 % to 1.799 % (−14 %) (JUCE's oversampler still runs its later stages on two channels).

**P6-SATURE-2. Settled fast paths: Spread's angle, the settings copy, the shaper per Type.** Kind: performance. Priority: medium. Effort: S. **Bit-exact.** §3 b, c, e. Expected: 5-10 % of the shaper plus 2 transcendental per sample with Spread on. Test: every legacy render (`LegacySatureW2Dsp`) identical, each Type, Spread on and off.

*As built* (1 December 2026, every project): Spread's `cos` and `sin` are worked out only when its amount changes; when every setting smoother is settled at a chunk's start, their six checks are made once for the chunk. Left out: a shaper specialised per Type (its six weight tests are branches the CPU predicts once a Type settles). Test: as P6-SATURE-1. CPU with Spread 50 %: Windows −1 %, Mac −5 %; at the defaults Windows +2 % (within spread), Mac +2 %.

**P6-SATURE-3. No `%` per sample.** Kind: performance. Priority: low. Effort: S. **Bit-exact.** §3 d.

*As built* (1 December 2026, every project): the dry delay's write and read positions wrap with one comparison. Test: as P6-SATURE-1.

**P6-SATURE-4. Linear phase: the matched path as one base-rate FIR.** Kind: performance. Priority: medium. Effort: M. **Changes output** (float rounding; the response is the same to 1e-7); old projects keep the up/down path through the DSP revision. For Linear phase only (the minimum-phase composite is IIR). The composite of the up FIR, the Lagrange delay and the down FIR, decimated, is a base-rate FIR of about (up taps + down taps + 4) / factor taps; it replaces two oversampler passes per channel by one short FIR [4]. Expected: Linear phase from 5.73x Comp toward the minimum-phase figure (to measure). Test: Wet 0 / Dry 0 / Drive 0 still flat within 0.1 dB and `added` within 1e-6 of today's at Drive 0; aliasing figures unchanged.

*Step 5* (it changes rounding).

**P6-SATURE-5. SIMD half-bands for the oversamplers.** Kind: performance. Priority: medium. Covered by `exciter.md` P6-EXCITER-3 (shared `SwitchedOversampler`).

*With P6-EXCITER-3 and CORE-11.*

**P6-SATURE-6. Slow curve fluctuation (IVGI's "Fluctuation").** Kind: feature. Priority: low. Effort: S. **Needs a parameter** (approval); default 0 keeps output. A slow, smoothed random walk on Drive (±0.5 dB at most) and bias, so long notes vary like analog gear (documented in outline by Klanghelm, not fetched; behaviour inferred). Auto gain follows the moving Drive from the table. Test: at 0, bit-identical; at 100 %, Drive's excursion within its bound.

*Deferred to step 6* (parameter).

## 7. Sources

1. J. Parker, V. Zavalishin, E. Le Bivic, "Reducing the aliasing of nonlinear waveshaping using continuous-time convolution", DAFx 2016: https://www.dafx.de/paper-archive/2016/dafxpapers/20-DAFx-16_paper_41-PN.pdf
2. S. Bilbao, F. Esqueda, J. Parker, V. Välimäki, "Antiderivative antialiasing for memoryless nonlinearities", IEEE SPL 24(7), 2017: https://ieeexplore.ieee.org/document/7914273
3. JUCE `dsp::Oversampling`: https://docs.juce.com/master/classjuce_1_1dsp_1_1Oversampling.html ; L. de Soras, HIIR: http://ldesoras.free.fr/prod.html#src_hiir
4. P. P. Vaidyanathan, Multirate Systems and Filter Banks (polyphase identities: an up-filter-down cascade with no nonlinearity in between is a base-rate filter), Prentice Hall 1993; summary: https://ccrma.stanford.edu/~jos/sasp/Multirate_Noble_Identities.html
5. Dubspot, best saturation plugins 2026 (Decapitator, Saturn 2 and more): https://blog.dubspot.com/best-saturation-plugins-2026
6. MusicRadar, best saturation plugins: https://www.musicradar.com/news/best-saturation-plugins
7. Mix Elite, the 11 best saturation plugins in 2026 (free and paid): https://mixelite.com/?p=28651
