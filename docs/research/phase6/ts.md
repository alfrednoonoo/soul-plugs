# Soul TS: Phase 6 DSP review

Code read: `plugins/ts/src/TsDsp.cpp`, `TsDsp.h`, `TsProcessor.cpp`, and from `fancy-core/include/fancy/dsp/`: `Detector.h` (`DetectorFilter`), `Svf.h`, `Smoother.h`. Design note: `docs/ts.md` (with its "As built"), model `docs/research/ts-model.py`. Earlier research: `docs/research/new-plugins-features.md` §1 (the feature survey of 20 items, decisions 1 to 5). CPU: `docs/ts.md` "As built" (0.59-0.64x Comp at defaults; Clip output at 4x 1.21x). Python checks were run in a scratch folder outside the repo (`tsbass.py`, a line-by-line port of `gainDbFor`); their results are quoted where used.

## 1. What ours does

Chunks of at most `maxChunk` samples (`TsDsp.cpp:209-214`). One loop per chunk for detection and gain, one for the clipper, one for the mix.

| # | Block | Where | Cost / latency |
|---|---|---|---|
| 1 | Input sanitise (non-finite to 0) for both channels and both sidechain channels; block peaks for the sidechain warning. A mono bus reads channel 0 twice (`channels[min(ch, numChannels - 1)]`) | `TsDsp.cpp:262-268` | 4 `isfinite` per sample; mono costs as stereo |
| 2 | Detector source: main, sidechain, Mid or Side | `:270-280` | Mid/Side: both channels then filter the same signal |
| 3 | `DetectorFilter::filter` per channel: SVF high-pass and low-pass, each blended in by a smoothed amount | `:282-287`, `Detector.h:23-40` | 2 SVF ticks per channel per sample, **also with both filters off** (the defaults) |
| 4 | Smoothed Attack, Sustain, Pump (20 ms one-pole) | `:289-291` | 3 `next()` |
| 5 | `gainDbFor`, once (Link, the default) or per channel: peak envelope (instant up, 10 ms down); `20·log10`; fast (0.1/20 ms) and slow (Speed/20 ms) followers in dB; peak memory falling 6 dB/s; transient amount `a`; Sustain window by Contour (Sharp `exp`, Medium linear, Smooth `cos`); sustain amount `s`; Pump memory; gain in dB | `:159-199` | 1 `log10` per follower per sample, plus 1 `exp` (Sharp) or `cos` (Smooth) |
| 6 | Gain: `pow(10, dB/20)` per channel, skipped when exactly 0 dB | `:307-308` | 2 `pow` per sample whenever shaping, **even when linked** (both channels have the same dB) |
| 7 | Rings: the input written to `audioRing` and to `dryRing` (same value, same index), read at Lookahead and at the total latency | `:310-321` | two rings holding identical data |
| 8 | Apply: per channel, or Mid only / Side only with the mean of the two gains | `:323-338` | |
| 9 | History columns: `20·log10` of the input peak every sample | `:343-350` | 1 `log10` per sample, display only |
| 10 | Clip output (only when on): Limit's cubic soft knee at 0 dBFS, at the base rate or inside JUCE's polyphase IIR oversampler (2x default, 4x), then a hard clamp at ±1 for the downsampler's overshoot | `:354-385`, `:41-52`, `:58-63` | Clip at 4x: 1.21x Comp (`docs/ts.md` "As built"); oversampler latency when on |
| 11 | Wet, Dry, Listen (processed − dry), Output, bypass, switch fade | `:388-418` | |
| 12 | History: `20·log10` of the output peak every sample; the column length recomputed (atomic load, division) every sample | `:420-429` | 1 `log10` per sample, display only |
| 13 | Sidechain-missing warning per block | `:435-444` | per block |

Latency: Lookahead (Off, 1, 2 or 5 ms) plus the oversampler's when Clip and Oversampling are on (`:131-135`); a change fades out, swaps, clears and fades in (`:222-237`). `ScopedNoDenormals` in `TsProcessor::processAudio` (per the suite's grep in `core.md`). Measured CPU: 0.409 % at defaults, 0.59x Comp; Clip at 4x 0.840 %, 1.21x (run 45036995817).

## 2. Usual and best methods

| Block | Ours | Usual method | Best known method | Verdict | Source |
|---|---|---|---|---|---|
| Transient detection | fast minus slow follower in dB, over a span set by Sensitivity, less a dead band | two envelope followers on the same signal, one with a slower attack; the VCA follows their difference (SPL's Differential Envelope Technology) | the same, in dB so it is level-independent | best | [1], [2] |
| Level envelope under the followers | peak of |x|, instant attack, 10 ms one-pole release | peak or RMS envelope | a peak envelope with a hold of at least one period of the lowest note, so bass doesn't ripple | **should change** (P6-TS-1) | model below, [3] |
| Sustain detection | peak memory (−6 dB/s) minus fast follower, shaped by a Length window | second differential pair with slow release vs fast release (SPL) | either; ours gives a defined Length | fine | [1] |
| Gain smoothing | none after the followers: the 0.1 ms fast attack sets how fast the gain moves | the same (VCA follows the control voltage) | the same, or lookahead so the gain can rise before the hit | fine (Lookahead offered) | [2] |
| Gain to linear | `pow` per channel | `exp`/`pow` | one `pow` when linked; `exp(dB · ln10/20)` if measured faster | **should change** (§3 c) | |
| Detector filters | 2nd-order SVF HP/LP blended in | SC high-pass | same | best | `core.md` |
| Output clipper | cubic knee, oversampled by IIR half-bands, hard clamp after | soft clip, sometimes oversampled | same; or ADAA at the base rate | fine | [4] |
| Dry path with the minimum-phase oversampler | pure integer delay | same | phase-matched or linear-phase oversampler when Dry is mixed in | **check** (P6-TS-6) | `comp.md` §5 |
| Multiband | none (decided as a later Wave item) | Neutron, Transify, Punctuate: 2-4 bands | LR split, per-band shaping | missing by decision | `new-plugins-features.md` decision 3 |

**Bass ripple in the level envelope (should change).** The peak envelope releases over 10 ms (`TsDsp.cpp:144`, `:161`). On a steady low note the envelope falls between peaks and jumps back at each one; the fast follower (0.1 ms attack) follows the jump, the slow one (Speed) doesn't, so the difference reads as a transient twice per cycle. A port of `gainDbFor` in Python (scratch `tsbass.py`), steady sine at −6 dBFS, Attack +12 dB, Link on, Medium:

| Settings | 20 Hz | 25 Hz | 30 Hz | 40 Hz | 50 Hz and up |
|---|---|---|---|---|---|
| defaults (Sensitivity 60 %, Dead band 1 dB) | gain 0-0.70 dB, THD −28.7 dB | −35.0 dB | −47.4 dB | clean | clean |
| Sensitivity 100 %, Dead band 0 | gain 1.2-5.5 dB, THD −14.2 dB | −16.3 dB | −18.1 dB | −21.4 dB (60 Hz −26.6) | |
| Sustain +12 instead, Sensitivity 100 %, Dead band 0 | THD −10.6 dB | −13.3 dB | −15.5 dB | −19.3 dB | |

So at the defaults a 20-25 Hz sub (an 808's fundamental) is distorted, and at the most sensitive settings any bass under 60 Hz is. A hold of 25 ms on the peak envelope (the period of 40 Hz, longer than a half period at 20 Hz) before its 10 ms release brings all of these to −111 dB (the model's floor) and still gives a kick its full +12 dB at the onset (model: a 55 Hz kick with a 5 ms click). It delays the envelope's fall by 25 ms, which shifts where Sustain starts reading by the same amount; Length runs from the hit, so the effect is small (to be measured in the model before building). A 10 ms hold only fixes 40 Hz and up.

## 3. Performance

| # | Hot spot | Where | Estimated gain | Output |
|---|---|---|---|---|
| a | History: `log10` of the input peak (`:344`) and of the output peak (`:420`) every sample, only to take a column maximum. `toDb` is non-decreasing, so keep the linear maxima and convert once per column | `TsDsp.cpp:344`, `:420`, `:422` | 2 of the 3 `log10` per sample at defaults: an estimated 20-30 % of TS at its defaults | bit-exact |
| b | The column length: an atomic load and a division every sample | `:422` | hoist per chunk | bit-exact |
| c | Two `pow` per sample when linked, though `gainDb[0] == gainDb[1]` | `:298`, `:307-308` | one `pow` per sample saved while shaping | bit-exact (same input, same function) |
| d | The Sustain window: `exp` (Sharp) or `cos` (Smooth) every sample, even once `u` has reached 1 (window exactly 0: `exp(−5)·0` and `0.5 + 0.5·cos(π) = 0`) or when Sustain is 0 | `:189-194` | most samples between hits on drums: skip when `u == 1` or `sustainDb == 0` | bit-exact (both give `s = 0`; `sustainDb · s` adds ±0, which leaves the sum and the `== 0.0` test unchanged) |
| e | Both detector SVFs tick with both filters off (the defaults) | `:287`, `Detector.h:23-40` | 4 SVF ticks per sample: an estimated 15 % of TS at defaults | bit-exact while off; see P6-CORE-8 for the switch-on case |
| f | Mid or Side detector: the same signal filtered twice, then the larger of two equal values taken | `:279`, `:287`, `:298` | one channel's filters | bit-exact |
| g | Mono bus: channel 0 read and processed as both channels | `:264`, `:315-341` | about half of the detection and ring work on mono tracks (kick, snare: the main use) | bit-exact (the second channel is discarded at `:398`) |
| h | `audioRing` and `dryRing` hold the same samples | `:317-318` | one ring, two read points: half the ring memory and one write per channel | bit-exact |
| i | Per-sample `isfinite` on the sidechain even when it isn't the detector | `:265` | skipped already (`useSidechain`); fine | |

Already good: rings use masks, not `%`; exactly 0 dB skips the `pow` so defaults are bit-exact; the clipper is out of the path when off; Lookahead/Clip/Oversampling switches are faded.

## 4. The leaders

Who is most used: 2026 roundups of transient shapers name SPL Transient Designer, NI Transient Master, Waves Smack Attack, Oxford TransMod and iZotope Neutron among paid, and Kilohearts Transient Shaper and Flux BitterSweet as free [5], [6], [7]; DAW stock shapers (Logic Enveloper, FL Transient Processor, Cubase EnvelopeShaper) are counted in the same lists [6]. The full feature survey is `new-plugins-features.md` §1; this section adds how the leaders work and how ours compares now that it is built.

### Paid

| Plugin | Why most used | What sets it apart | How (documented / inferred) | Ours |
|---|---|---|---|---|
| SPL Transient Designer (hardware and Plugin Alliance) | the original, in every list [5], [6] | level-independent Attack (±15 dB) and Sustain (±24 dB), no threshold | documented: two envelope followers, the VCA follows their difference; a similar pair for release [1], [2] | equal: the same principle in dB; ours adds Speed, Length, Contour, Pump and filters |
| NI Transient Master | in most lists [6] | two knobs, very simple; Limit output | documented by NI (not fetched) | equal (Clip output) |
| Waves Smack Attack | in most lists [6] | attack and sustain shapes drawn as curves; duration; sensitivity; listen to the change | documented by Waves (not fetched) | equal on Listen, Sensitivity, duration; **worse**: no attack shape choice (survey item 19, deferred) |
| Oxford TransMod | in the lists; SOS review [8] | frequency-conscious detection, threshold and dead band, rise-time control, "Warmth" | documented [8] | equal on Dead band and filters |
| iZotope Neutron Transient Shaper | in the lists [6] | up to 3 bands; Precise / Balanced / Loose global modes and Sharp / Medium / Smooth contour | documented [9] | equal on Contour; **missing**: multiband (decided later, survey item 18) |

### Free

| Plugin | Why most used | What sets it apart | How | Ours |
|---|---|---|---|---|
| Kilohearts Transient Shaper | free in Kilohearts Essentials; in every free list [10] | Attack, Pump, Sustain, Speed; soft clip | documented [10] | equal (Pump and Speed taken from it) |
| Flux BitterSweet | free since 2007, widely recommended [11] | one Bitter ↔ Sweet knob; Mid, Side or both; up to 16 channels | documented [11] | better on control; equal on M/S |
| Logic Enveloper (stock) | Logic's shaper | Attack and Release gain, Threshold, Lookahead | documented by Apple (not fetched) | equal |
| FL Transient Processor (stock) | FL Studio's | Attack, Drive, Release, split frequency | documented by Image-Line (not fetched) | equal, without the split |

## 5. Common mistakes

| Mistake | Why it matters | Ours | Source |
|---|---|---|---|
| Threshold-based detection, so quiet and loud hits are shaped differently | inconsistent results | OK: dB difference, level-independent; the model's −6 vs −30 dBFS kick within 1.2 dB | [1], `docs/ts.md` |
| Envelope ripple on low notes read as transients | bass distortion, pumping on sustained subs | **MISTAKE** `TsDsp.cpp:144`, `:161`: THD −29 dB at 20 Hz (defaults), −14 to −21 dB at 20-40 Hz (most sensitive) | model §2, [3] |
| Shaping the noise floor between hits | hiss pumping | OK: −90 dBFS floor fade (`:170`) | `docs/ts.md` |
| Boosting attack with no headroom: clipped output | overs | OK: Clip output option | |
| Clipper at the base rate | aliasing | OK: oversampled by default (2x) | [4] |
| Gain applied per channel unlinked by default | stereo image shifts on panned hits | OK: Link on by default | |
| Dry mixed against a minimum-phase oversampled wet | combing near the top when Dry is up with Clip on | **check**: Dry is a pure delay (`:312`, `:320`) of the oversampler's integer latency | `comp.md` §5 |
| Latency change on switching without a fade | clicks | OK: fade, swap, refill (`:222-237`) | |
| Detector Mid/Side computed but applied in L/R | wrong part shaped | OK: Channels Mid only / Side only apply in M/S (`:325-333`) | |
| Denormals in followers during silence | CPU spikes | OK: FTZ; the dB followers sit at −200, not denormal | |

## 6. Proposed Phase 6 items

**P6-TS-1. Hold the level envelope for 25 ms before it releases.** Kind: quality / correctness. Priority: high. Effort: S. **Changes output** (detection on any material); old projects keep today's envelope through the DSP revision (P6-CORE-1). No parameter. Model §2: THD on steady 20-60 Hz sines from −14 to −47 dB today to under −100 dB, kick onsets unchanged. Test: a 25 Hz sine at Attack +12, Sensitivity 100 %, Dead band 0: THD < −80 dB; the existing kick tests (Attack +6 within the first 10 ms, the two levels within 1.2 dB) still pass; a v1.7.4 state renders bit-identical.

*Not in step 3* (30 November 2026): a quality item that changes the sound; step 5.

**P6-TS-2. History in the linear domain, column length per chunk.** Kind: performance. Priority: high. Effort: S. **Bit-exact.** No approval. §3 a, b. Expected: 20-30 % of TS at defaults. Test: the history values compared bit for bit with the old code; legacy renders identical.

*As built* (30 November 2026, every revision): the history's input and output columns keep their linear peaks and convert to dB once per column (the conversion never falls as the level rises, so the values are the same to the bit); the column length once per chunk. Test: `tests/TsP6Tests.cpp` compares audio and every column with a frozen v1.7.4 copy (`tests/LegacyTsV174Dsp.*`), ten settings sets, stereo and mono, one or two sidechain channels, still and moved half-way. CPU (`ts p6 cpu`, run 46530982345, Windows, median of five, 48 kHz, 128 samples, Attack +6, Sustain −6 dB, the frozen v1.7.4 engine against a new instance in the same run; with TS-3, 4 and 5): stereo 0.576 % to 0.343 % (−40 %), a mono bus 0.556 % to 0.325 % (−42 %), the Mid detector 0.577 % to 0.334 % (−42 %).

**P6-TS-3. One `pow` when linked; skip the Sustain window when it can't matter.** Kind: performance. Priority: medium. Effort: S. **Bit-exact.** No approval. §3 c, d. Expected: 1 `pow` and 1 `exp` or `cos` per sample while shaping drums. Test: legacy renders at each Contour, Link on and off.

*As built* (30 November 2026, every revision): linked, the right channel takes the left's gain (the same dB, so the same `pow`); the Sustain window isn't worked out past Length (every Contour gives exactly 0 there) or with Sustain at 0. Test: as P6-TS-2.

**P6-TS-4. Mono and Mid/Side detection computed once; one ring.** Kind: performance. Priority: medium. Effort: S. **Bit-exact.** No approval. §3 f, g, h. Expected: about half of the detection cost on mono tracks. Test: mono-bus test and legacy renders identical.

*As built* (30 November 2026, every revision): while both detectors have heard the same since the last reset (Mid, Side, a mono bus or a mono sidechain), one is filtered and the other takes its state; they part for good on the first chunk that differs. One input ring, read at Lookahead for the shaped path and at the full latency for Dry. Test: as P6-TS-2, mono and mono sidechain included.

**P6-TS-5. Skip the off detector filters.** Kind: performance. Priority: medium. Effort: S. Bit-exact while off (shared P6-CORE-8). Test: legacy renders; Highpass switched on mid-file without a click.

*As built* (30 November 2026, TS's **revision 1**, = P6-CORE-8): a detector cut whose blend is exactly 0 doesn't run and restarts from rest when it leaves 0. Test: Highpass switched on half-way: identical to v1.7.4 before, different after, finite throughout; revision 1 with no cut switched on renders as v1.7.4.

*A/B step 1* (5 December 2026: FancyBench `revisions`, build of run 46702352700, on the user's eight clips; figures are the difference's worst 400 ms window against the signal, where step 1 of section 5's rule needs −60 dB or lower): Highpass jumping 20 to 200 Hz every 2 s and 20 to 500 Hz every 0.5 s: **inaudible** on all sixteen renders (−332.8 dB or lower, rounding only). The improvement ships.

**P6-TS-6. Measure, and if needed fix, the Dry phase with Clip at 2x/4x.** Kind: correctness (verification first). Priority: low. Effort: S for the test. A sweep through Wet 0 dB + Dry 0 dB with Clip on at 2x and 4x: if the sum dips more than 0.5 dB below 20 kHz, delay Dry through the same all-pass phase (or use the linear-phase FIR half-bands when Dry is up). Changes output only then, old path kept.

*Measured* (30 November 2026, `ts p6 dry phase`, run 46530982345, Windows): Wet 0 dB + Dry 0 dB, Clip on under the knee, against the +6.02 dB of an exact sum. Oversampling off: 0.00 dB everywhere. 2x: −0.12 dB at 10 kHz, −1.94 at 15 kHz, −10.48 at 18 kHz, −8.10 at 20 kHz. 4x: −0.28 dB at 15 kHz, −2.37 at 18 kHz, −11.34 at 20 kHz. Over the 0.5 dB limit, so the fix is due (Dry through the same phase, or the linear-phase half-bands while Dry is up); it changes the sound, so it moves to step 5, for new instances only.

**P6-TS-7. Two-band mode.** Kind: feature. Priority: low. Effort: M. **Needs parameters and a layout change** (approval); the survey's decision 3 already put it later. LR 24 split (`MinPhaseCrossover`), the same engine per band. Default one band keeps old output. Test: model first; the split sums flat at Attack and Sustain 0.

*Deferred to step 6* (parameter and layout).

## 7. Sources

1. Sound On Sound, SPL Transient Designer review (Differential Envelope Technology, level independence): https://www.soundonsound.com/reviews/spl-transient-designer
2. SPL Transient Designer 4 (model 9842) manual excerpt, envelope followers and VCA: https://audio.manualsonline.com/manuals/mfg/spl/9842.html?p=7
3. U. Zölzer (ed.), DAFX, 2nd ed., ch. 4 (envelope detection and its ripple), Wiley 2011: https://www.dafx.de/DAFX_Book_Page_2nd_edition/index.html
4. J. Parker, V. Zavalishin, E. Le Bivic, "Reducing the aliasing of nonlinear waveshaping using continuous-time convolution", DAFx 2016: https://www.dafx.de/paper-archive/2016/dafxpapers/20-DAFx-16_paper_41-PN.pdf
5. Artists in DSP, the 7 best transient shaper plugins (2026): https://artistsindsp.com/the-7-best-transient-shaper-plugins-for-drums-that-slap-2026/
6. Born Creative, best transient shaper plugins (2026): free, stock and paid: https://borncreativeaudio.com/blog/best-transient-shaper-plugins
7. Pluginoise, 8 best transient shaper plugins 2026: https://pluginoise.com/8-best-transient-shaper-plugins/
8. Sound On Sound, Oxford TransMod review: https://www.soundonsound.com/node/4910537 ; TransMod manual: https://www.hhb.co.uk/wp-content/uploads/user_manual_20141103152919_26568.pdf
9. iZotope Neutron 4, Transient Shaper: https://s3.amazonaws.com/izotopedownloads/docs/neutron4/en/transient-shaper/index.html
10. Kilohearts Transient Shaper: https://kilohearts.com/products/transient_shaper ; MusicRadar on it: https://www.musicradar.com/news/kilohearts-transient-shaper-offers-direct-dynamics-control
11. Flux BitterSweet (free): https://flux.audio/project/bittersweet-v3/ ; Production Expert: https://www.production-expert.com/production-expert-1/free-plugin-flux-bitter-sweet
