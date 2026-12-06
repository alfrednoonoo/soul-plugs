# Soul Limit: Phase 6 DSP review

Code read: `plugins/limit/src/LimitDsp.cpp`, `LimitDsp.h`, `LimitProcessor.cpp`, and from `fancy-core/include/fancy/dsp/`: `TruePeakLimiter.h`, `LoudnessMeter.h` (with `TruePeakMeter`), `MinPhaseCrossover.h`, `Svf.h`, `Smoother.h`. Design note: `docs/limit.md`. CPU: `docs/measurements/limit.txt` and the W3 figures in `docs/limit.md` §8. Tests: `tests/LimitTests.cpp`, `LimitW1Tests.cpp` to `LimitW3Tests.cpp`. The shared `TruePeakLimiter` is reviewed in `comp.md`; items shared with it are cross-referenced, not repeated. Python models were run in a scratch folder (not the repo): a line-by-line port of the limiter's linked path (§5, Lookahead changes) and of the true-peak guard against a 16x FFT reference.

## 1. What ours does

Blocks are cut into chunks of at most 256 samples (`LimitDsp.cpp:269-276`). Settings are read once per chunk (`:312`, `:352-361`). Brackets mean "at the oversampled rate".

| # | Block | Where | Cost / latency |
|---|---|---|---|
| 1 | Oversampling or band-count change: fade out, swap, clear, fade in | `LimitDsp.cpp:316-349` | only while switching |
| 2 | Smoothed input gain (-Threshold), ceiling gain (with a 0.05 dB margin when True peak is on), clip ceiling: one-pole, 20 ms | `:356-361`, `:395-396`, `:413`; `Smoother.h:34-45` | 3 `next()` per sample |
| 3 | DC filter, first-order 5 Hz high-pass, only when on | `:180-181`, `:372-386`, `:400-404` | 0 when off |
| 4 | Into the limiter's scale: x × gain / ceiling | `:406-411` | 2 divisions per sample |
| 5 | Bands 2-4 (Phase 4 W3): `MinPhaseCrossover` (LR24/48 TPT SVFs plus all-pass compensation), each band pushed 3 dB into its own base-rate `TruePeakLimiter` (sample peaks, 5 ms fixed delay), summed | `:417-425`, `:590-645`; `MinPhaseCrossover.h:110-172` | skipped at one band; four bands add 2.08x Comp (`limit.md` §8); +240 samples latency at 48 kHz |
| 6 | [Upsampling] `juce::dsp::Oversampling<float>`, half-band polyphase IIR (minimum) or FIR equiripple (linear), first stage 0.06 transition / -100 dB, later 0.12 / -90, -80 | `:117-140`, `:461-466` | 4x minimum phase: 6 samples (`limit.txt`: 318 vs 312) |
| 7 | [Soft clipper] linear to 6 dB under its ceiling, then a cubic knee, only when on | `:434-444`, `:647-658` | a `log10` per oversampled sample while clipping, for the display (`:443`) |
| 8 | [Core limiter] shared `TruePeakLimiter`: peak detector (true peak: 16-tap windowed sinc, 3 phases at Off, 1 phase (midpoint) at 2x-8x, plus the aligned sample), sliding minimum over the Lookahead window, release (exponential or linear; Auto release adds a 30 ms hold, a slow path at 8x Release and a sustained/recent weight), attack smoothing by cascaded moving averages (Clean/Dense three, Punchy two over the last 60 %), gain delay so Lookahead never changes latency, audio delay, clamp at ±1 | `:446`; `TruePeakLimiter.h:180-250`, `:330-368`, `:381-411`, `:453-489`; settings `LimitDsp.cpp:21-49` | latency (5 ms + 8) × factor (`:27-30`); Link < 100 % calls `pow` per channel per sample (`TruePeakLimiter.h:205`) |
| 9 | [Listen] delayed input minus output | `:448-452` | |
| 10 | [Downsampling] | `:472` | in the latency above |
| 11 | True-peak guard: a second `TruePeakLimiter` at the base rate after the filters, 1 ms window, smooth shape, 50 ms release, 32 taps × 7 phases (8x) | `:51-63`, `:484-501` | +64 samples (48 + 16) |
| 12 | Back to the ceiling's scale, final clamp at Ceiling, overs counter | `:505-521` | |
| 13 | History columns (input, output, GR, clip) | `:523-540` | 3 `log10` per sample (`:527-529`) and a division (`:532`) |
| 14 | Loudness meter (BS.1770 K-weighting, 100 ms blocks, histogram gating, LRA) and true-peak meter (4x, 24 taps per phase), on the output before dither and Output | `:542-543`; `LoudnessMeter.h:35-51`, `:176-280`, `:335-403` | 2 biquads per channel per sample; meter interpolates 3 phases × 24 taps per channel whenever the window can beat the held peak |
| 15 | Dither (TPDF ±1 LSB, optional 2nd-order error feedback (1 - z⁻¹)²), then Output gain (with Gain lock), switch fade, bypass against the delayed dry | `:278-308`, `:556-582` | `%` twice per sample (`:564`, `:569`) |

Latency at 48 kHz: 312 samples at Off, 318 at 4x minimum phase (`limit.txt`), +240 with 2-4 bands. Constant for any Lookahead. `ScopedNoDenormals` at `LimitProcessor.cpp:268`.

Measured CPU (`limit.txt`, run 42844407735, 48 kHz, 128 samples, 12 dB pushed): 4x + True peak 3.639 % (6.23x Comp), 4x True peak off 2.576 % (4.41x), Off 2.038 % (3.49x), 8x 5.616 % (9.62x). True peak therefore costs 1.06 % at 4x, 29 % of Limit. At defaults, not pushed: 2.599 % (4.45x Comp, run 45897768844).

## 2. Usual and best methods

| Block | Ours | Usual method | Best known method | Verdict | Source |
|---|---|---|---|---|---|
| Peak hold | monotonic-queue sliding minimum, O(1) amortised | sliding min, or a hold counter | Lemire's streaming min/max; Signalsmith's limiter uses the same | best | [1], [2] |
| Attack smoothing | 2-3 cascaded box averages whose support is within the hold window | one-pole attack (can overshoot) or a box | cascaded boxes inside the hold (Signalsmith) | best | [1] |
| Release | one-pole toward 1 in linear gain, or constant dB rate; Auto: second slow path weighted by how sustained the reduction is | one release, or program-dependent (Waves ARC, Ozone IRC) | program-dependent release; detail is proprietary | fine (THD 0.057 % at 40 Hz with 10 dB GR, `limit.txt`) | [3], [4] |
| Parameter changes inside the core | a new window or shape restarts the averages at the delayed applied gain; the gain delay jumps; the gain-delay line isn't written while its delay is 0 | rarely documented | keep each gain curve consistent across a change (run old and new paths and take the lower gain) | **should change** (P6-LIMIT-1) | model §5 |
| True-peak detection | windowed-sinc polyphase: 4x (Off), midpoint at 2x-8x, then an 8x 32-tap guard | BS.1770 Annex 2: 4x, 48-tap FIR | oversample the whole limiter, then a post-filter guard (what Pro-L 2 documents) | best in design; costly in code (§3 a-c) | [5], [6], [7] |
| Interpolator arithmetic | scalar double, one accumulator per phase, phases one after another | same | independent accumulators per phase (SIMD across phases); or half-band cascades | **should change** for cost (P6-LIMIT-2) | `comp.md` P6-COMP-4 |
| Oversampling | JUCE half-band IIR or FIR, whole limiter and clipper at the high rate | same | same; FabFilter recommends 4x-8x | fine | [7], [8] |
| Multiband | LR24/48 min-phase split, independent band limiters 3 dB under the ceiling, then the full-band stage | independent bands (Limiter No6, Ozone before IRC 5) | Ozone IRC 5: four bands, the bands contributing most to the peak attenuated first | fine; coupled allocation is a low item (P6-LIMIT-10) | [9], [10] |
| Loudness meter | BS.1770-4 K-weighting recomputed per rate, energy-domain gating, 0.1 LU histograms | libebur128 (histogram mode the same idea) | same | best | [5], [11] |
| Dither | TPDF ±1 LSB, seeded; shaped = (1 - z⁻¹)²; Output gain applied after it | TPDF, then shaping; dither last | psychoacoustically weighted shaping (Lipshitz-Vanderkooy-Wannamaker 9-tap F-weighted); nothing after the quantiser | **should change**: gain after dither (P6-LIMIT-4); shaping curve (P6-LIMIT-8) | [12], [13], [14] |
| Ceiling scaling | divide by the smoothed ceiling before the delay, multiply by the current one after | apply the threshold as a level, not a scale | delay the multiplying gain by the latency so the two cancel | **should change**, low (P6-LIMIT-7) | §5 |
| DC filter | one-pole high-pass at 5 Hz | same | same | best | |
| Soft clipper | cubic knee, at the oversampled rate | same, or ADAA at base rate | oversampled is enough | best | |

**Lookahead and Style changes (should change).** `setSettings` (`TruePeakLimiter.h:142-169`) is called every chunk (`LimitDsp.cpp:353`). When the window or shape changes, `configureStages` refills the moving averages with `min(lastGain)` (`:168`), the gain already applied, not the newest computed gain, so a reduction still pending in the pipeline is lost. The gain delay `wait = maxWindow - window` (`:216-227`) then reads from a different point, and the line isn't written while `wait` is 0, which happens at Off with Lookahead 5 ms and in the band limiters with Lookahead ≥ 4.84 ms. The model in §5 shows peaks up to +9 dB reaching the final clamp. Comp, MultiComp and `OutputCeiling` never call `setSettings`, so the fix touches only Limit.

**Interpolator cost (should change).** See §3 a-c.

**Dither placement (should change).** `ditherSample(...) * out * fade` (`LimitDsp.cpp:571`): the Output knob and Gain lock scale the already-quantised signal, so it is off the 16- or 24-bit grid and the host's own truncation is then undithered. FabFilter's manual: "With any further processing, like gain changes ... the effects of dithering will be lost" [12]. The note's signal path draws it this way on purpose (`docs/limit.md`, "Signal path"), but it defeats the dither whenever Output or Gain lock isn't 0 dB.

**Ceiling scaling (should change, low).** `ceilings[i]` is stored for input sample i (`:408`) and multiplied into output sample i (`:507-509`), which is the input of i - latency. While Ceiling moves, unlimited material changes level by `c[n]/c[n-L]`: for a -1 to -3 dB move, up to 0.52 dB; -6 to -1 dB, up to 1.72 dB, for tens of ms (scratch calculation, 20 ms smoother, L = 318). The ceiling itself still holds.

## 3. Performance

Counts are per base-rate sample, both channels, while the limiter is working (Threshold pushed, which is how Limit is used). The early-out at `TruePeakLimiter.h:474` almost never fires on a master: `largestGain` is about 2 for these windowed sincs, so it needs the 16 or 32 nearest samples all under about -6 dB.

| # | Hot spot | Where | Estimated gain | Output |
|---|---|---|---|---|
| a | **The guard's interpolator**: 32 taps × 7 phases, scalar double, one phase after another, plus a 32-sample `abs`/`max` scan: about 450 multiply-adds and 64 compares per sample. This is most of the 1.06 % that True peak costs at 4x (`limit.txt`) | `TruePeakLimiter.h:469-486`, settings `LimitDsp.cpp:60-61` | the seven phases are independent sums over the same window: two phases per SSE2 instruction, each phase keeping its own accumulator in the same tap order, so about 2.5-3x on this block, roughly 0.6 % of the 1.06 % | bit-exact (same order, no FMA: the build has no `/arch` or `/fp:fast`) |
| b | The main limiter at Off: 16 taps × 3 phases, the same scalar loop | `TruePeakLimiter.h:477-486` | as (a), smaller: about 100 multiply-adds per sample | bit-exact |
| c | The main limiter oversampled: 1 phase × 16 taps per oversampled sample, plus the 16-sample scan, so at 4x 128 multiply-adds and 128 compares per base sample. The scan costs as much as the interpolation it is meant to skip, and it never skips while limiting | `TruePeakLimiter.h:471-475` | skip the scan while it keeps failing (it can only pass again once the loud samples have left the window: keep the index of the last sample over the bound); about 40 % of this block while limiting | bit-exact |
| d | Integer `%` with a run-time divisor (an `idiv`) several times per sample in the core (`:184`, `:223`, `:226`, `:249`, `:274`, `:284`, `:288`, `:318`, `:450`, `:462`, `:495`) and in Limit's dry line (`LimitDsp.cpp:564`, `:569`). With 4 bands at 4x: about 80 `idiv` per base sample (four band limiters, the oversampled core and the guard) | as listed | an `idiv` is 20-40 cycles: an estimated 5-10 % of Limit's cost; compare-and-wrap instead | bit-exact; shared with P6-COMP-2 |
| e | History: three `log10` per sample, then a max (`LimitDsp.cpp:527-529`). `peakDb` is non-decreasing, so the max of the dB values equals `peakDb` of the max: keep the linear extremes and convert once per column | `:527-529`, `:533-538` | 3 `log10` per sample, about 5 % of Limit at Off | bit-exact |
| f | The column length is recomputed every sample, with an atomic load and a double division | `:532` | hoist to the chunk | bit-exact |
| g | Link under 100 %: a `pow` per channel per sample even when both gains are 1 (no reduction): `own * pow(linked/own, link)` is then `1 * pow(1, link)`, exactly 1 | `TruePeakLimiter.h:205` | 2 `pow` per oversampled sample whenever not limiting | bit-exact (skip when `linked == own`) |
| h | The clipper's display `log10` per oversampled sample while clipping: keep the largest `before/after` ratio and convert once per base sample | `LimitDsp.cpp:442-443` | 1 `log10` per oversampled sample while clipping | bit-exact (monotonic) |
| i | Multiband: four full `TruePeakLimiter`s, each storing its history twice and reading it through `%` only to find the centred sample (`peakOf`, `TruePeakLimiter.h:448-450`). A plain delay of `interpolatorDelay` samples would do | `:442-451` | small, part of (d) | bit-exact |
| j | `MovingAverage::push` divides by the length every sample, three stages per channel | `TruePeakLimiter.h:319` | a stored reciprocal is cheaper but rounds differently | changes output: not worth a second path |

Already good: Off features cost nothing (DC filter, clipper, bands and Listen are branched out per chunk); the 256-sample chunk keeps the scratch arrays on the stack and in L1; the sliding minimum is O(1) amortised; the loudness meter gates on 0.1 LU histograms, not stored blocks. Denormals: the release paths approach 1, not 0, and the DC filter decays in double under `ScopedNoDenormals` (`LimitProcessor.cpp:268`). The running sum in `MovingAverage` is double: over an hour its drift is around 1e-12, far under the 1e-9 margin of the early-out.

## 4. The leaders

Who is most used: 2026 limiter roundups put FabFilter Pro-L 2 first and name Ozone's Maximizer and Waves L2 as the other paid standards; LoudMax and Limiter No6 are the usual free picks [15], [16], [17]. A KVR thread on the best limiter names the same set plus Sonible smart:limit and TDR Limiter 6 GE [18].

### Paid

| Plugin | Why most used | What sets it apart | How (documented / inferred) | Ours |
|---|---|---|---|---|
| FabFilter Pro-L 2 | first in every roundup [15], [16], [17] | eight styles; a lookahead "transient" stage and a release stage; Attack separate from Lookahead; true-peak limiting with up to 32x oversampling; Unity gain; loudness metering | documented: styles, the transient stage's lookahead, true-peak behaviour and the advice to oversample with it [6], [7], [19]. Inferred: each style is a set of envelope and release rules | equal on true peak (oversampled core plus guard), Gain lock and metering; **worse**: three styles, and no Attack separate from Lookahead (P6-LIMIT-9) |
| iZotope Ozone Maximizer | in every roundup; IRC 5 named a favourite on KVR [18] | IRC (Intelligent Release Control) modes; IRC IV shapes the spectrum to cut pumping; IRC 5; transient emphasis; soft clip; upward compression | documented: IRC modes, character styles, IRC IV's spectral shaping [4]; IRC 5, soft clip, transient emphasis [10], [20]. Inferred: how IRC 5 allocates the reduction | equal on the clipper; **worse** on multiband: ours limits bands independently, then the full band (P6-LIMIT-10) |
| Waves L2 Ultramaximizer | the classic brickwall, in every list [16] | ARC (auto release), IDR dither and noise shaping, very low CPU | documented: ARC and IDR [3]. Inferred: IDR is a psychoacoustic shaping filter | equal on auto release; **worse** on dither: plain (1 - z⁻¹)² shaping, and the gain after it (P6-LIMIT-4, P6-LIMIT-8) |
| Logic Adaptive Limiter (stock) | Logic's master limiter [21] | "rounds and smooths peaks" like a driven analog stage; Optimal lookahead set automatically; NoOver | documented [21]. Inferred: a soft knee in front of the brickwall | equal: the soft clipper plus True peak cover it |
| Ableton Live Limiter (stock) | Live's default master limiter | Lookahead 1.5/3/6 ms; Stereo, L/R and M/S link; true peak (Live 12) | documented [22] | equal: Lookahead is continuous; Link and M/S built in Phase 4 |

### Free

| Plugin | Why most used | What sets it apart | How | Ours |
|---|---|---|---|---|
| LoudMax | the standard free pick, two controls, very low CPU [15], [17] | Threshold and Output only; ISP detection | documented [23]. Inferred: single-band lookahead peak limiter | better: ours does what it does plus oversampling and the guard |
| Limiter No6 (vladg) | "the champion of free limiters" [17]; it inspired TDR Limiter 6 GE [9] | five modules in series: a slow RMS compressor to steady the crest factor, peak limiter, HF limiter, clipper, true-peak limiter; M/S and multiband; 4x | documented: modules and their purpose [24] | equal on clipper, true peak, M/S and bands; **missing**: the slow RMS pre-stage and an HF limiter (Soul Comp and Soul DS in the chain cover them: no item) |
| DAW stock limiters (Studio One Limiter2, FL Maximus) | ship with the DAWs | Maximus is multiband | documented by their vendors (not fetched) | as above |

## 5. Common mistakes

| Mistake | Why it matters | Ours | Source |
|---|---|---|---|
| One-pole attack with lookahead: the gain isn't down by the peak | overs | OK: boxes inside the hold, `TruePeakLimiter.h:381-411` | [1] |
| Attack smoothing longer than the hold | overs | OK: support ≤ window (`:393`, `:402`) | [1] |
| Lookahead change that changes the latency | host compensation breaks | OK: constant, `LimitDsp.cpp:27-30` | |
| Lookahead or style change mid-stream that drops pending gain reduction | overs up to +9 dB in the model, caught only by the clamp | **MISTAKE** `TruePeakLimiter.h:167-168`, `:216-227` | model, §2 |
| "True peak" from sample peaks only | ISP overs on conversion | OK: oversampled core plus a base-rate guard after the downsampler | [5], [6] |
| Limiting oversampled, then trusting the downsampler not to add peaks | the anti-image filter's ringing raises peaks above the ceiling (Pro-L 1 did this) | OK: the guard runs after the filters (`LimitDsp.cpp:484-501`) | [7] |
| Hard clamp as the only safety | aliasing when it engages | OK: a last resort, counted (`:513-518`) | |
| Dither, then gain | the dither no longer matches the output grid | **MISTAKE** `LimitDsp.cpp:571-572` | [12] |
| Noise shaping that only pushes noise up, without weighting | (1 - z⁻¹)² raises total noise power 6x over flat; at 44.1 kHz part of it lands where hearing is still sensitive | partly: `LimitDsp.cpp:295-305` | [13], [14] |
| Release in linear gain, so deep reductions release faster in dB | pumping differs with depth | fine: chosen, and Linear (constant dB/s) is offered (`TruePeakLimiter.h:334-337`) | [1] |
| K-weighting coefficients hard-coded for 48 kHz | wrong loudness at other rates | OK: recomputed per rate | [5], [11] |
| True-peak meter at a fixed 4x at any rate | under-reads at 44.1 kHz on worst-case tones (BS.1770 allows it) | minor: 4x, 24 taps (`LoudnessMeter.h:303`); the guard, not the meter, holds the ceiling | [5] |
| Stereo link by averaging | one channel overs | OK: min of the gains, or a dB blend that never rises above the channel's own (`TruePeakLimiter.h:199-206`) | |
| Ceiling scaling not time-aligned with the delayed audio | level bumps while automating | **MISTAKE** (low) `LimitDsp.cpp:408`, `:507-509` | §2 |
| Denormals in release or DC paths | CPU spikes | OK | |
| Allocation on a setting change | glitches | OK: `setSettings` doesn't allocate | |

## 6. Proposed Phase 6 items

**P6-LIMIT-1. Keep pending gain reduction across Lookahead and Style changes.** Kind: correctness. Priority: high. Effort: M. **Changes output**, only while Lookahead or Style moves during playback; old projects keep today's path through `stateVersion`. No approval. On a reshape, restart the averages at the newest computed gain (the minimum still pending in the window), and always write the gain-delay line so a later non-zero `wait` reads real values (`TruePeakLimiter.h:167-168`, `:216-227`). Expected: no over reaches the final clamp when Lookahead is automated. Test: the model's case (Lookahead swept 0.1-5 ms on the dense test mix, every Style, Off and 4x, 1 and 4 bands): peak before the clamp ≤ ceiling + 0.01 dB; a v1.7.4 state with static settings renders bit-identical.

*As built* (30 November 2026, Limit's **revision 1**): not as proposed. Restarting the averages at the newest computed gain isn't enough: when the window changes, the gain delay reads from another point, and the one gain that covers a pending peak (computed exactly one window after it) can be skipped or read early. So `TruePeakLimiter::Settings::holdPendingOnReshape` (Limit sets it from revision 1, for the final stage and the bands) always writes the gain-delay line, and on a new window or shape it holds the gain, for the next `maxWindow` samples (until every pending sample is out), at or under the smallest gain still pending: every gain computed in the last `maxWindow` + 1 samples (each pending peak's covering gain is one of them) and the pipelines' releasing gains (at or under every peak still in the hold). A second change inside the hold keeps the lower value. The averages still restart as before; nothing after the change needs them for a pending peak. Cost: a scan of the line (2 × 985 values at 4x) per change, and only while Lookahead or Style moves. The model (`docs/research/phase6/limit-model.py`, a port of the linked core at the base rate, pushed 12 dB on the dense test mix, Lookahead moved every 256 samples): v1.7.4 +0.5 to +3.2 dB before the clamp across the three Styles, with Auto release on and off; the fix +0.000 dB; with static settings both +0.000. During a continuous sweep the hold lowers the output by 0.2 dB RMS. Revision 0 keeps v1.7.4's. Test: `tests/LimitP6Tests.cpp`, the shared limiter as Limit drives it (base rate, 4x and a band limiter, Link 100 % and 50 %, sweeps and jumps, every Style): revision 1 at most +0.01 dB, revision 0 over +1 dB somewhere; and Limit with Lookahead moving every block, Off and 4x, 1 and 4 bands, under Ceiling with no overs.

*A/B step 1* (5 December 2026: FancyBench `revisions`, build of run 46702352700, on the user's eight clips; figures are the difference's worst 400 ms window against the signal, where step 1 of section 5's rule needs −60 dB or lower): Threshold −6 dB, Dither off. Style switching Clean and Dense every 2 s: **inaudible** on all eight (bit-identical). Lookahead gliding 0.1 to 5 ms over 4 s: **may be heard** on all eight, worst window −31.1 to −52.9 dB (whole clip −40.1 to −63.4). Steps 2 and 3 (`difference.wav`, then ABX) are the user's.

*A/B steps 2 and 3* (6 December 2026, the user, Lacinato ABX, `old.wav` against `new-matched.wav`, 16 trials, 12 or more right = heard): Lookahead on the break: 6/16 (p = 0.89), **not heard**, so the improvement ships.

**P6-LIMIT-2. Interpolators: phases computed together, and the scan skipped while it keeps failing.** Kind: performance. Priority: high. Effort: S. **Bit-exact.** No approval. §3 a-c; one change with P6-COMP-4 (same file). Expected: about 0.6-0.7 % at 4x with True peak (from 3.64 %), the most of any Limit item. Test: the limiter bit-identity tests and every legacy render; the `limit cpu` rows before and after.

*As built* (30 November 2026): with P6-CORE-5, in step 2 (`core.md`).

**P6-LIMIT-3. History and the clip display in the linear domain.** Kind: performance. Priority: medium. Effort: S. **Bit-exact** (display values identical). §3 e, f, h. Test: a unit test feeding the same blocks to the old and new column code and comparing every column bit for bit.

*As built* (30 November 2026, every revision): a column keeps the largest input and output levels, the smallest gain and the largest clip ratio, and converts each to dB once, when the column is pushed; the clipper keeps `before / after` per base sample, not its dB value. Since each conversion never falls as its value rises, the columns are the same to the bit. The column length is read once per chunk. Test: `tests/LimitP6Tests.cpp` compares every column of every render against the frozen v1.7.4 copy (`tests/LegacyLimitV174Dsp.*`), with the clipper, the bands, Listen, silence and levels well over the ceiling.

**P6-LIMIT-4. Dither last.** Kind: correctness. Priority: medium. Effort: S. **Changes output** whenever Dither is on and Output or Gain lock isn't 0 dB; old path by `stateVersion`. No approval. Apply Output, Gain lock and the switch fade before `ditherSample`; bypass still mixes the dry signal after. Expected: the output sits on the 16- or 24-bit grid, so the host's truncation adds nothing. Test: Dither 16-bit, Output -3 dB: every output sample × 32768 is an integer (today it isn't); the noise spectrum is flat TPDF.

*As built* (30 November 2026, Limit's **revision 1**): the Output knob, Gain lock and the oversampling fade scale the signal before `ditherSample`, so the output is on the grid. With Dither off the two orders are the same number, so only Dither on with Output or Gain lock off 0 dB changes. Revision 0 keeps v1.7.4's. Test: Dither 16 and 24, plain and shaped, Output -3 dB with Gain lock, settings moving: every revision-1 sample times 2^15 (or 2^23) is an integer, against over 1000 that aren't at revision 0; plain 16-bit stays within 1.5 steps of the undithered output.

*A/B step 1* (5 December 2026: FancyBench `revisions`, build of run 46702352700, on the user's eight clips; figures are the difference's worst 400 ms window against the signal, where step 1 of section 5's rule needs −60 dB or lower): Dither 16-bit, Output −3 dB: **inaudible** on the drum loop and the chords, **may be heard** on six; worst window −31.1 to −77.8 dB. 16-bit shaped, Output −6 dB: the same two pass, −20.9 to −66.9 dB. Over the whole clip the difference is at the dither's level (−62.4 to −80.6 dB); its worst windows are the clips' quietest passages. Steps 2 and 3 (`difference.wav`, then ABX) are the user's.

*A/B steps 2 and 3* (6 December 2026, the user, Lacinato ABX, `old.wav` against `new-matched.wav`, 16 trials, 12 or more right = heard): the lead: 10/16 (p = 0.23), **not heard**, so the improvement ships.

**P6-LIMIT-5. No integer modulo per sample (core and Limit's dry line).** Kind: performance. Priority: high (shared). Effort: S. **Bit-exact.** No approval. §3 d, i; one change with P6-COMP-2. Test: bit-identical renders; CPU rows.

*As built* (30 November 2026, every revision): the core's share went in with P6-CORE-5; Limit's dry line now wraps by comparison (the latency is always under its length). Test: the bit-exact renders of P6-LIMIT-3. CPU (`limit p6 cpu`, run 46490731468, Windows, the frozen v1.7.4 engine against today's in the same run, 12 dB pushed; with P6-CORE-5 and P6-LIMIT-3): 4x with True peak 2.373 % to 2.125 % (−10 %), oversampling off 1.461 % to 1.260 % (−14 %), 4x with the clipper 2.424 % to 2.172 % (−10 %).

**P6-LIMIT-6. Skip the link `pow` when there is no reduction.** Kind: performance. Priority: low. Effort: S. **Bit-exact.** §3 g. Test: Link 50 % legacy render identical; CPU at Link 50 % on quiet material.

*As built* (30 November 2026): with P6-CORE-5, in step 2 (`core.md`).

**P6-LIMIT-7. Delay the ceiling's multiplying gain by the latency.** Kind: correctness. Priority: low. Effort: S. **Changes output** while Ceiling moves; old path by `stateVersion`. Keep a ring of the ceiling gains and multiply output sample i by the one stored for its input. Expected: no 0.5-1.7 dB level bump on unlimited material while Ceiling is automated. Test: a sine 20 dB under, Ceiling automated -1 to -6 dB: output level steady within 0.01 dB.

*As built* (30 November 2026, Limit's **revision 1**): a ring of the smoothed ceiling gains (sized and wrapped as the removed lines) is written per input sample and read back at the latency, so each output is multiplied by the gain its input was divided by, and the final clamp uses the same one. With Ceiling still, the two are the same number. Revision 0 keeps v1.7.4's. Test: a sine 20 dB under Ceiling, oversampling off, Ceiling -1 to -6 dB and back: revision 1's output is the delayed input within 0.01 dB, revision 0's moves by over 0.3 dB (about 1.1 dB by hand from the 20 ms smoother over 312 samples).

*A/B step 1* (5 December 2026: FancyBench `revisions`, build of run 46702352700, on the user's eight clips; figures are the difference's worst 400 ms window against the signal, where step 1 of section 5's rule needs −60 dB or lower): Dither off, Ceiling gliding −1 to −6 dB over 4 s: **may be heard** on all eight, worst window −53.0 to −57.3 dB (whole clip −57.6 to −60.8), just short; over 0.5 s, −41.2 to −42.2 dB. Levels within 0.02 dB. Steps 2 and 3 (`difference.wav`, then ABX) are the user's.

*A/B steps 2 and 3* (6 December 2026, the user, Lacinato ABX, `old.wav` against `new-matched.wav`, 16 trials, 12 or more right = heard): the break: 7/16 (p = 0.77), **not heard**, so the improvement ships.

**P6-LIMIT-8. Psychoacoustically weighted noise shaping for the shaped dither choices.** Kind: quality. Priority: low. Effort: S. **Changes output** of the two shaped choices; old projects keep (1 - z⁻¹)² through `stateVersion`. No new parameter if it replaces the curve (appending choices instead needs approval). The 9-tap F-weighted filter of Lipshitz, Vanderkooy and Wannamaker at 44.1 kHz, its 48 kHz design, and (1 - z⁻¹)² kept at other rates [13], [14]. Expected: lower weighted noise than today's shaping (figure to come from the model). Test: a Python model first; the shaped noise's F-weighted level against today's.

**P6-LIMIT-9. Attack separate from Lookahead.** Kind: feature. Priority: low. Effort: M. **Needs a parameter** (approval); its default keeps today's shape, so old projects are bit-exact. Pro-L 2's Attack and Ozone's transient emphasis let transients through for a set time inside the lookahead [19], [10]; ours ties the attack to the window (Punchy uses its last 60 %). Implement as the box support inside the hold, shorter than the window. Test: a drum loop at 6 dB GR, Attack 0 vs 100 %: output crest factor differs by at least 1 dB, with no overs.

**P6-LIMIT-10. Coupled multiband: cut the band that causes the peak first.** Kind: quality. Priority: low. Effort: L. **Changes output** with 2-4 bands only; old path kept. No new parameter if it replaces the band stage, otherwise a choice (approval). Today each band is limited 3 dB under the ceiling on its own (`LimitDsp.cpp:590-633`), so a band can be cut where the sum wouldn't have peaked. Proposal: compute the full-band required gain, then share it across bands by each band's contribution to the peak sample. Model in Python first. Test: kick plus pad, 6 dB GR: the pad band's gain-reduction RMS at least 3 dB lower than today's, with the same ceiling.

## 7. Sources

1. G. Luff (Signalsmith Audio), "Designing a straightforward limiter": https://signalsmith-audio.co.uk/writing/2022/limiter/
2. D. Lemire, "Streaming maximum-minimum filter using no more than three comparisons per element", 2006: https://arxiv.org/abs/cs/0610046
3. Waves L2 Ultramaximizer (ARC, IDR): https://www.waves.com/plugins/l2-ultramaximizer
4. iZotope Ozone 9 Maximizer help (IRC modes, character styles, IRC IV): https://s3.amazonaws.com/izotopedownloads/docs/ozone9/en/maximizer/index.html
5. ITU-R BS.1770 (loudness; Annex 2, true peak): https://www.itu.int/rec/R-REC-BS.1770
6. FabFilter Pro-L 2 help, true peak limiting: https://www.fabfilter.com/help/pro-l/using/truepeaklimiting
7. FabFilter Pro-L 2 help, oversampling (Pro-L 1's output above the ceiling): https://www.fabfilter.com/help/pro-l/using/oversampling
8. JUCE `dsp::Oversampling`: https://docs.juce.com/master/classjuce_1_1dsp_1_1Oversampling.html
9. Limiter No6 on KVR (multiband, M/S; Limiter 6 GE): https://www.kvraudio.com/product/limiter-no6-by-vladg-sound
10. iZotope Ozone Maximizer feature page (IRC 5, soft clip, transient emphasis): https://www.izotope.com/en/products/ozone/features/maximizer
11. libebur128: https://github.com/jiixyz/libebur128
12. FabFilter Pro-L 2 manual (dithering): https://fabfilter.com/downloads/pdf/help/ffprol2-manual.pdf
13. S. Lipshitz, J. Vanderkooy, R. Wannamaker, "Minimally audible noise shaping", JAES 39(11), 1991: https://www.aes.org/e-lib/browse.cfm?elib=5979
14. R. Wannamaker, "Psychoacoustically optimal noise shaping", JAES 40(7/8), 1992: https://www.aes.org/e-lib/browse.cfm?elib=7042
15. Produce Like A Pro, best limiter plugins: https://producelikeapro.com/blog/best-limiter-plugins/
16. Icon Collective, best limiter plugins: https://iconcollective.edu/best-limiter-plugins
17. Bedroom Producers Blog, best free limiters: https://bedroomproducersblog.com/2011/07/24/bpb-freeware-studio-best-free-limiter-vstau-plugins/
18. KVR forum, "Best limiter": https://www.kvraudio.com/forum/viewtopic.php?p=9211881
19. FabFilter Pro-L 2 help, advanced settings (Lookahead for the transient stage): https://www.fabfilter.com/help/pro-l/using/advancedsettings
20. Sound On Sound, Ozone 12 review (IRC 5): https://www.soundonsound.com/node/4934322
21. Apple, Logic Adaptive Limiter: https://help.apple.com/logicpro/mac/9.1.6/en/logicpro/effects/chapter_4_section_2.html and https://support.apple.com/guide/logicpro-ipad/lpip6fcabd78/ipados
22. Ableton Live audio effect reference (Limiter): https://www.ableton.com/en/manual/live-audio-effect-reference/
23. LoudMax: https://loudmax.blogspot.com/
24. Bedroom Producers Blog, Limiter No6 released (module notes): https://bedroomproducersblog.com/2012/06/26/limiter-no6-released/
