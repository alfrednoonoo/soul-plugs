# Soul Comp: Phase 6 DSP review

Code read: `plugins/comp/src/CompDsp.cpp`, `CompDsp.h`, `CompProcessor.cpp`, and from `fancy-core/include/fancy/dsp/`: `Compression.h`, `Detector.h`, `Upward.h`, `Smoother.h`, `Svf.h`, `TruePeakLimiter.h`. Design note: `docs/comp.md`. CPU: `docs/measurements/comp*.txt`. Earlier research: `docs/research/2026-11-market-report-detailed.md` §4, `docs/enhancements.md` §3 (all ten items built or dropped). Models were run in a scratch folder (not the repo); the limiter model is described in §5.

## 1. What ours does

Everything in brackets runs at the oversampled rate (Off, 2x, 4x, 8x). The audio is cut into chunks of at most 64 samples (`CompDsp.cpp:996-1007`).

| # | Block | Where | Cost / latency |
|---|---|---|---|
| 1 | Input sanitise (non-finite to 0), dry delay write, copy into the work buffers | `CompDsp.cpp:1016-1031` | one `isfinite` per sample per channel; `%` per sample (`:1018`) |
| 2 | Host-sync virtual kick into the key buffer (only with Detector = Host sync) | `CompDsp.cpp:1034-1038` | n.a. when off |
| 3 | [Upsampling] `juce::dsp::Oversampling`, half-band stages: FIR equiripple (linear) or polyphase IIR (minimum); first stage transition 0.06, -100 dB, later stages 0.12, -90/-80 dB. The key gets its own upsampler only for sidechain inputs | `CompDsp.cpp:180-197`, `:1043-1063` | latency 55 (2x) / 69 (4x) samples, linear phase (`docs/measurements/comp.txt`); CPU at defaults 0.29 %, 4x 2.27 % (7.8x), 8x 4.14 % (14.2x) (`comp-q25.txt`) |
| 4 | [Per-sample parameter smoothing] 10 + 4 + 18 (EQ) one-pole smoothers; cut coefficients (a `tan`) recomputed each sample while a cut moves; EQ coefficients every 16 samples while a band moves | `CompDsp.cpp:660-713`, `Smoother.h:315-326` | ~32 `next()` calls per oversampled sample even when everything is settled |
| 5 | [M/S encode] for the M/S link modes | `CompDsp.cpp:723-728` | 4 flops |
| 6 | [Character Pre] ADAA shaper with tilt pre/de-emphasis | `CompDsp.cpp:731-733`, `:116-135` | only when on |
| 7 | [Detector source] feed-forward input, or the previous output sample (Feedback), Detector input select, M/S pairing | `CompDsp.cpp:735-773` | |
| 8 | [Detector filters] SVF high-pass then low-pass (TPT, Simper form), 12/24/48 dB/oct Butterworth cascades, each blended in/out by a smoothed amount; then up to six matched second-order EQ sections | `CompDsp.cpp:377-394`, `:356-373`, `Detector.h:216-224`, `Svf.h:37-47` | 2 SVF ticks per channel per sample at defaults, **even though both cuts are off** (blend 0) |
| 9 | [Level] one-pole mean square, then `10·log10` | `Detector.h:227-233`, `CompDsp.cpp:792` | 1 `log10` per channel per oversampled sample. RMS size default 5 ms; 0 ms = instantaneous peak; at 2x-8x the average is never shorter than 0.1 ms (`CompDsp.cpp:549`) |
| 10 | [Stereo link] each channel's dB level moves toward the louder by Link amount | `CompDsp.cpp:795-801` | |
| 11 | [Auto threshold] gated 3 s power average, offset updated every 16 samples | `CompDsp.cpp:807-826` | 1 `log10` per 16 samples when on |
| 12 | [Gain computer] log domain, quadratic soft knee centred on threshold (or "Weird" knee starting at threshold), Range cap | `Compression.h:18-44`, `CompDsp.cpp:870-873` | a few flops |
| 13 | [Ballistics] default: branching one-pole on the gain reduction in dB (attack when the target rises), with Hold, Auto (two-stage program-dependent release), Linear release. Classic: smooths the level (from the knee floor) before the gain computer. Optical: signal-dependent attack, two-stage release with memory | `Compression.h:89-118`, `:150-185`, `CompDsp.cpp:855-896` | default a few flops; **Optical calls `std::exp` every sample** (`Compression.h:171`, `:178`) |
| 14 | [Upward lift] its own follower on the same ballistics | `CompDsp.cpp:905-918`, `Upward.h:262-273` | only when on or decaying |
| 15 | [Pre-comp delay] audio delayed 0-250 ms behind the detector | `CompDsp.cpp:835-836`, `:922-923` | latency = Pre-comp; two `%` per oversampled sample |
| 16 | [Gain] `pow(10, -GR/20)` (and a second `pow` with lift), make-up `pow` | `CompDsp.cpp:925-929`, `:670` | **1-2 `pow` per channel per oversampled sample, even at 0 dB of reduction**; make-up `pow` every sample while Auto make-up is on, even when settled |
| 17 | [Character Post], preview, Listen to removed, history | `CompDsp.cpp:932-975` | history is a running max, no transcendental per sample |
| 18 | [Downsampling] | `CompDsp.cpp:1062` | in the latency above |
| 19 | Wet/Dry/Output/bypass mix against the delayed dry; switch fade | `CompDsp.cpp:1072-1095` | `%` per sample (`:1081`) |
| 20 | Output limiter (Limit output): shared `TruePeakLimiter`, box shape, 2 ms window, 50 ms release, 16-tap 4x interpolator, clamp at ±1 | `CompDsp.cpp:1097-1098`, `TruePeakLimiter.h:180-250` | +104 samples latency at 48 kHz |

Total latency = oversampling + Pre-comp + limiter (`CompDsp.cpp:151-162`); Dry is delayed by all but the limiter (`:1014`). The processor sets `ScopedNoDenormals` (`CompProcessor.cpp:393`).

## 2. Usual and best methods

| Block | Ours | Usual method | Best known method | Verdict | Source |
|---|---|---|---|---|---|
| Detector topology | gain computer on the instantaneous/RMS level in dB, then branching attack/release on the gain reduction in dB | Giannoulis et al.: log-domain detector placed after the gain computer, branching or decoupled peak detector | Same paper recommends the log-domain, post-gain-computer "smooth" detector; ours is that, with branching | best | [1] |
| Peak/RMS | one-pole mean square, 0 ms = peak | one-pole or sliding-window RMS; peak = |x| | sliding RMS (exact window) or a quadrature (Hilbert) envelope for ripple-free low frequencies | fine (one-pole lets RMS size move smoothly; its ripple on bass is a known trade-off, see P6-COMP-7) | [1], [2] |
| Program-dependent release | Auto: release at T/10 down to a slow envelope at T | dual time constant (SSL, 1176 "two-stage" release) | dual time constant, or release scaled by the crest factor | best (documented) | [1], [3] |
| Knee | quadratic, centred | quadratic (Giannoulis eq. 4) | same | best | [1] |
| Feedforward/feedback | both; feedback reads the previous output **after make-up and Character** | feedback taps the VCA output, before make-up | before make-up, so the output gain doesn't move the threshold | **should change** (P6-COMP-5) | [1] |
| Sidechain filters | TPT SVF HP/LP, Butterworth cascades, blendable | biquads | TPT SVF (modulation-safe) | best | [4] |
| Sidechain EQ | matched 2nd-order sections, coefficients every 16 samples while moving | RBJ biquads | matched (Vicanek) sections | best | [5] |
| Lookahead | Pre-comp: audio delayed behind the detector, no hold | delay the audio; some add a hold/min-filter so the gain is down before the peak | Pro-C 3: lookahead 0-20 ms; ours to 250 ms with reported latency | fine | [6] |
| Oversampling | JUCE half-band FIR or IIR, whole compressor (detector, filters, gain computer, gain) at the high rate | oversample the gain path only | oversample the gain computer and the gain multiply; linear filters (detector EQ) can run at the base rate | fine; the detector EQ at 8x is the one waste (P6-COMP-6) | [7], [1] |
| Alias of fast gain changes | 0.1 ms minimum average when oversampled; measured -100.9 dBFS at 4x, -56.8 dBFS at Off | oversampling | same | best | `comp.txt` |
| dB/gain conversion | `std::log10`, `std::pow` per channel per oversampled sample | same, or fast approximations | skip when the result is known (0 dB); a polynomial `exp2/log2` only if measured faster (MultiComp's Fast maths measured slower on MSVC, `docs/measurements/multicomp-q26.txt`) | fine; skip the known cases (P6-COMP-1) | `multicomp-q26.txt` |
| Output limiter | sliding minimum (monotonic queue) + one-pole release + box average; 16-tap 4x interpolator; aims at exactly 1.0; clamp | peak hold + smoothing | Signalsmith-style hold + cascaded boxes, true-peak target with a margin | fine; no true-peak margin (P6-COMP-8) | [8], [9] |
| Parameter smoothing | one-pole, snaps to target | one-pole or linear ramps | same | best | |

**Feedback tap (should change).** In feedback mode the detector reads `previousOutput`, set to `compressed = delayed * reductionGain * makeupGain`, then Character Post (`CompDsp.cpp:929-935`, read at `:735-736`). Auto make-up therefore raises the level the detector sees by the make-up amount: turning Auto make-up on in feedback mode makes it compress harder, which then changes the make-up. Giannoulis's feedback design takes the VCA output before make-up [1]. A fix stores `delayed * unityGain` (before make-up and Character) for the feedback path. Changes output in feedback mode with make-up or Character Post on; needs the old path for old projects.

**Detector EQ at 8x (should change, low).** The six-band detector EQ and the 48 dB/oct cuts are linear filters on the detector only, but run at the oversampled rate (`CompDsp.cpp:789-790`). The measured cost of six bands with 48 dB/oct cuts is +73 % of the defaults at 1x (`comp-w2-sceq.txt`); at 8x it is eight times that. Running them at the base rate needs the filtered key upsampled (the key upsampler already exists, `:1054`). Changes output.

## 3. Performance

| # | Hot spot | Where | Estimated gain | Output |
|---|---|---|---|---|
| a | `pow(10, -reduction/20)` every sample even when the reduction is exactly 0 (below threshold, most of the time on many tracks). `pow(10, -0.0)` is exactly 1, so skipping it is exact | `CompDsp.cpp:925` | up to 2 `pow` per oversampled sample below threshold; at 4x that is 8 per base sample. Estimate 10-25 % of the defaults' cost when not compressing | bit-exact |
| b | Make-up `pow` every sample while Auto make-up is on, even when `makeup` is settled | `CompDsp.cpp:670` | 1 `pow` per oversampled sample; cache while settled | bit-exact |
| c | Detector HP/LP SVFs tick every sample while both cuts are off (blend exactly 0, settled). `x + (h - x) * 0` is `x` for finite `h`, so the output is identical while off; but the filter state would then differ when the cut is switched on later | `CompDsp.cpp:789`, `Detector.h:219-223` | 2 SVF ticks per channel per oversampled sample at defaults (~20 % of the detector path) | bit-exact while off; changes output after a cut is switched on mid-render (reset the state at switch-on, as the EQ bands already do at `:329-337`) |
| d | Integer `%` with a run-time divisor (an `idiv`, 20-40 cycles of latency) in the per-sample loops | `CompDsp.cpp:835-836` (twice per oversampled sample), `:1018`, `:1081`; `TruePeakLimiter.h:184, 249, 274, 284, 288, 318, 450, 495` | ~4-6 `idiv` per base sample at 1x, ~10 at 4x; replace by compare-and-wrap or power-of-two masks | bit-exact |
| e | 18 EQ smoother `next()` + 54 `isSettled` checks per oversampled sample with every band off | `CompDsp.cpp:689-695` | keep a "some band moving" flag set by `setNewTargets` | bit-exact |
| f | Optical: `std::exp` every sample in both attack and release | `Compression.h:171`, `:178` | 1 `exp` per channel per oversampled sample. The release term `1-exp(-1/(R(1+3m)))` could be cached and recomputed every 16 samples (memory moves at 2-6 s time constants) | changes output (Optical only) |
| g | Unlinked limiter (not used by Comp: Comp's is linked) | `TruePeakLimiter.h:205` | n.a. | |
| h | The limiter's "can anything reach 1" scan (16 `abs`/`max`) and interpolation run in scalar double; the three phases can be computed in one pass over the taps as independent accumulators, which SSE2 vectorises with the same summation order | `TruePeakLimiter.h:469-486` | about 2x on the interpolator while limiting | bit-exact (no FMA contraction: the build has no `/arch` or `/fp` flags) |
| i | Character, upward, auto threshold, Listen: all skipped when off | | already good | |

No double-precision waste worth changing: the audio is float at the edges and double inside, which keeps the gain computer exact. Denormals: the follower decays geometrically to 0 in double; FTZ/DAZ from `ScopedNoDenormals` covers it.

## 4. The leaders

Who is most used: compressor roundups for 2026 name FabFilter Pro-C 2/3 as "best overall", UAD/Waves 1176 and LA-2A and the SSL bus compressor as the hardware classics, and TDR Kotelnikov and Klanghelm DC1A as the free picks [10], [11]; stock compressors are what most professionals actually reach for first [12].

### Paid

| Plugin | Why most used | What sets it apart | How (documented / inferred) | Ours |
|---|---|---|---|---|
| FabFilter Pro-C 2 / Pro-C 3 | top of every 2026 roundup [10], [11]; Production Expert poll [13] | 8 (Pro-C 2) / 14 (Pro-C 3) styles; lookahead 0-20 ms; oversampling to 4x (Pro-C 3: 32x); hold; 6-band SC EQ; Auto threshold; Character; Host sync | documented: style list, lookahead, hold, oversampling [6], [14]. Inferred: each style is a different detector/knee/ballistics set, not a circuit model | equal on features (Hold, Range, SC EQ, Auto threshold, Character, Host sync, Optical, 8x all built in Phase 4); **missing:** several styles (decided out of scope, `enhancements.md` "Removed"); ours has a tested output limiter Pro-C lacks |
| UAD 1176 / Waves CLA-76 | the most cited FET compressor in every guide [10], [11] | very fast attack (20 µs), program-dependent two-stage release, "all buttons" mode, feedback-ish ratio behaviour, colour | documented: 20-800 µs attack, 50-1100 ms release, ratios [15]. Inferred: UAD models the circuit (component level) | different by design: ours is clean; Attack to 0 ms covers speed; Auto release is the program-dependent part; colour via Character. Not a gap the brief allows (no hardware emulation) |
| Waves SSL G-Master Buss / UAD SSL G | the bus-glue standard [10] | fixed ratios 2/4/10, Auto release, feedforward VCA, high-pass in the SC | documented: controls [16]. Inferred: VCA feed-forward with RMS-ish detector | equal: ratio, Auto release, SC high-pass; ours has more |
| UAD LA-2A / Waves CLA-2A | the vocal leveller in every guide [11] | opto cell: program-dependent attack, two-stage release (fast ~60 ms to 50 %, then 1-15 s), memory after long reduction | documented: T4 timing figures [17] | equal: Optical mode (Phase 4) is exactly this three-part behaviour, modelled in `docs/research/comp-optical-model.py` |
| Logic Pro Compressor (stock) | ships with Logic; one of the most used compressors on Mac [12] | 7 circuit types (Platinum, Classic VCA, FET, Opto, ...), Distortion, auto gain, SC filter | documented [18] | as Pro-C: styles missing by choice |

### Free

| Plugin | Why most used | What sets it apart | How | Ours |
|---|---|---|---|---|
| TDR Kotelnikov (free edition) | "the usual free pick" [10] | separate peak and RMS release ("Release Peak" and "Release RMS"), "Peak crest" control, SC stereo sensitivity, very clean | documented: the crest and dual release controls [19]. Inferred: two detectors (peak and RMS) combined by a crest weighting | **worse**: ours has one detector (peak or RMS by RMS size) and one release. A crest-weighted peak/RMS blend is a real gap for bus use (P6-COMP-9, parameter approval) |
| Klanghelm DC1A | free, widely recommended for its two-knob simplicity [11] | two knobs, Deep and Relaxed modes, program-dependent everything, dual mono / stereo | documented [20]. Inferred: opto-like auto ballistics | equal: Optical + Auto release cover it; ours has more controls |
| Ableton Glue Compressor (stock) | the bus compressor most Live users use [21] | SSL-style, Soft clip on the output, Range, Dry/Wet | documented [21] | equal: ours has Range, Wet/Dry and a true-peak limiter instead of a soft clip |
| Ableton Compressor (stock) | Live's default | Peak / RMS / Expand modes, lookahead 0/1/10 ms, Log/Lin envelope, sidechain EQ | documented [21] | equal |
| Cubase / Studio One Compressor (stock) | shipped with the DAW [12] | Auto release, RMS/peak blend in Cubase ("Analysis" 0-100 between peak and RMS) | documented [22] | **worse** on the peak/RMS blend: same gap as Kotelnikov (P6-COMP-9) |

## 5. Common mistakes

| Mistake | Why it matters | Ours | Source |
|---|---|---|---|
| Smoothing in the linear gain domain with attack/release defined on the gain | attack and release change with depth; overshoot | OK: log domain, `Compression.h:89-118` | [1] |
| Attack/release smoothing before the gain computer (level smoothing) as the only mode | max GR depends on attack | OK: default is post-computer; Classic does it by choice (`docs/comp.md` "Ballistics") | [1] |
| Branching detector with a one-pole attack that overshoots on release switches | clicks | OK: one state, target compared each sample | [1] |
| Time constant not stated (63 % vs 90 %) | settings don't transfer | OK: documented, Attack = 90 % option | `docs/comp.md` |
| Gain computed at base rate with fast attack/peak detection: the gain's harmonics alias | audible aliasing on HF material | OK when oversampled (-100.9 dBFS at 4x); at Off -56.8 dBFS by design | `comp.txt`, [7] |
| Peak detection on a raw |x| at the oversampled rate swings the gain each half cycle | aliasing | OK: 0.1 ms minimum average, `CompDsp.cpp:549` | `docs/comp.md` |
| Short RMS window on bass: the detector ripples at 2f and modulates the gain (THD) | bass distortion | partly: one-pole 5 ms default ripples on < 100 Hz; Hold (0-500 ms) can fix it by hand | [2], `bench-2026-11-17.md` (MultiComp's 100 Hz THD) |
| Feedback detector reads the signal after make-up | make-up changes the amount of compression | **MISTAKE** `CompDsp.cpp:929-935` with `:735-736` | [1] |
| Auto make-up measured from the signal (pumps) | level pumping | OK: from settings, `CompDsp.cpp:510-515` | |
| Stereo link by averaging linear signals | one loud channel under-compressed | OK: max in dB with Link amount | [1] |
| No parameter smoothing; coefficient zipper | zipper noise | OK: all smoothed; `tan` per sample while moving | |
| NaN/Inf from the host propagating into filter states | permanent silence | OK: `sanitise`, `CompDsp.cpp:58-61`, `:1023` | |
| Denormals in long releases | CPU spikes | OK: `ScopedNoDenormals` (`CompProcessor.cpp:393`) | |
| Dry path not delayed by the wet latency | comb filtering in parallel use | OK: `:1014`, `:1081` | |
| Dry path not phase-matched to a minimum-phase oversampler | comb filtering near the top when Dry is up and the IIR filter is chosen | **check**: Dry is a pure delay (`:1087`) while the wet goes through the IIR half-bands' phase shift. Not measured; a sine sweep through Wet 0 dB + Dry 0 dB at 4x minimum phase would show it | inferred from the filter type |
| Lookahead without a hold, so the gain starts falling but isn't down at the peak | overshoot | n.a. by design: Pre-comp is a time shift, the Attack sets the shape; the output limiter covers brickwall use | |
| Output limiter aims exactly at 0 dBFS with a short interpolator | true-peak overs | **minor**: model of `TruePeakLimiter` at Comp's settings, +12 dB of noise low-passed at 10/16 kHz: output 0.05 / 0.14 dBTP after the clamp (8x reference); sines ≤ 0.03 dBTP | model in scratch, method of `docs/limit.md` |
| Limiter's sample-peak check misaligned with the interpolator | small sample overs left to the clamp | **minor**: `TruePeakLimiter.h:459-462` off for Comp; model: 1.00016 at +6 dB, 1.0084 (0.07 dB) at +40 dB before the clamp; the clamp holds | model |
| Modulo/division per sample | CPU | see §3 d | |

## 6. Proposed Phase 6 items

**P6-COMP-1. Skip the gain `pow` when the gain change is 0 dB, and cache make-up while settled.** Kind: performance. Priority: high. Effort: S. **Bit-exact.** No approval needed. Change `CompDsp.cpp:925` to `reduction == 0.0 ? 1.0 : pow(...)` and keep `makeupGain` until `makeup` moves (`:670`). Expected gain: 10-25 % of Comp's cost below threshold (largest at 4x and 8x). Test: the legacy render tests (`tests/LegacyCompDsp.*`) and the automation bit-identity test stay identical; CPU row "defaults" and "4x, quiet input" in `docs/measurements/`.

*As built* (30 November 2026): the reduction's `pow` is skipped at exactly 0 dB, and make-up's gain is kept until its dB value changes (in every revision: both are exact). Test: `tests/CompP6Tests.cpp` renders today's engine at revision 0 against a frozen v1.7.4 copy (`tests/LegacyCompV174Dsp.*`), thirteen settings sets that reach every path (feedback, M/S modes, Optical, Upward, Character Pre and Post, six bands, 24 and 48 dB/oct, Host sync, Listen to removed), at 1x to 8x, with variable block sizes and with settings moving half-way, to the bit. CPU (run 46432712957, Windows, same-run medians of five, 48 kHz, 128 samples): defaults 0.648 % (v1.7.4) to 0.554 % at revision 0 (−14 %) and 0.501 % at revision 1 (−23 %, the cuts at rest); 4x on quiet input 4.025 to 3.660 (−9 %) and 3.446 % (−14 %); 4x compressing at −30 dB 4.706 to 4.426 (−6 %) and 4.167 % (−11 %). Green on Windows and Mac.

**P6-COMP-2. Remove per-sample integer modulo from Comp and the shared limiter.** Kind: performance. Priority: high (shared with MultiComp and Limit, where it matters most). Effort: S. **Bit-exact.** No approval. Replace `%` by wrap-on-compare in `CompDsp.cpp:835-836, 1018, 1081` and in `TruePeakLimiter.h` (list in §3 d; coordinate with `core.md`). Test: bit-identical renders of Comp, MultiComp, Limit; CPU before/after.

*As built* (30 November 2026): the pre-comp and dry delays' positions advance and wrap by comparison; the limiter's part was CORE-5. Test: as P6-COMP-1.

**P6-COMP-3. Don't run settled-off work per sample: the 18 EQ smoothers and the off HP/LP cuts.** Kind: performance. Priority: medium. Effort: S. EQ smoothers: **bit-exact**. Cuts: bit-exact while off; switching a cut on mid-render starts its filter from rest instead of a running state, so **changes output** in that case only (gate it with `stateVersion`, or keep ticking the filters for old projects). Expected: ~15-20 % of the detector path at defaults. Test: legacy renders; a render that switches Highpass on mid-file under the new path, checked for no click (max sample step).

*As built* (30 November 2026): the EQ smoothers' loop runs only while one of them moves (a flag `setNewTargets` sets), in every revision. The cuts' part is P6-CORE-8, in revision 1 only (see `core.md`). Test: as P6-COMP-1, and the CORE-8 tests below.

**P6-COMP-4. Vectorise the limiter's interpolator across phases.** Kind: performance. Priority: medium (shared; Limit gains most). Effort: S. **Bit-exact** as long as no FMA contraction is enabled. Compute all phases in one pass over the taps, each phase its own accumulator in the same order (`TruePeakLimiter.h:477-486`). Test: limiter bit-identity tests; `limit cpu` row.

**P6-COMP-5. Feedback detection reads the output before make-up and Character.** Kind: correctness. Priority: medium. Effort: S. **Changes output** (feedback mode with Auto make-up or Character Post); old path kept by `stateVersion`. No parameter. Store `delayed * unityGain` in `previousOutput` (`CompDsp.cpp:935`). Expected: feedback compression no longer depends on make-up. Test: feedback mode, Auto make-up on vs off: same gain reduction trace (today they differ by the make-up's effect); a v1.7.x state renders as before.

*As built* (30 November 2026): **revision 1** (Comp's first): `previousOutput` is `delayed * unityGain`, after the reduction and lift and before make-up and Character Post; revision 0 keeps the output after both. Test: `tests/CompP6Tests.cpp`, feedback with Auto make-up and Character Warm Post against plain, at 1x and 2x, Stereo and Mid/Side: the per-block gain reduction is identical to the bit at revision 1 and differs at revision 0; revision 1 without feedback and without a cut switched on renders as v1.7.4 to the bit.

*A/B step 1* (5 December 2026: FancyBench `revisions`, build of run 46702352700, on the user's eight clips; figures are the difference's worst 400 ms window against the signal, where step 1 of section 5's rule needs −60 dB or lower): **may be heard** on all eight, at Threshold −24 dB, 4:1, Feedback detection and Auto make-up on, and at the extreme setting (8:1, Character Warm, Post). The detector no longer hears make-up, so it compresses less: the new engine is 3.6 to 3.9 dB louder (2.0 to 3.5 dB at the extreme setting). Level-matched, the worst window is −4.9 to −5.2 dB (−4.9 to −7.3), centred on 250 Hz to 1 kHz. It's the intended change, and big enough to be heard. Steps 2 and 3 (`difference.wav`, then ABX) are the user's.

*A/B steps 2 and 3* (6 December 2026, the user, Lacinato ABX, `old.wav` against `new-matched.wav`, 16 trials, 12 or more right = heard): the bass: 7/16 (p = 0.77), **not heard**, so the improvement ships. Level-matched, the slower compression wasn't heard, so what new instances get is the louder output Auto make-up was meant to give.

**P6-COMP-6. Run the detector EQ and steep cuts at the base rate when oversampling.** Kind: performance. Priority: low. Effort: M. **Changes output** (filter warping at the two rates; the key then needs its upsampler). No approval. Expected: with six bands and 48 dB/oct at 8x, most of the +73 % those features cost, times eight. Test: SC EQ model numbers (`comp-sceq-model.py`) still met; CPU row "six bands, 48 dB/oct at 8x".

**P6-COMP-7. Ripple-free low-frequency detection (quadrature envelope) as a detector option.** Kind: quality. Priority: low. Effort: M. **Changes output** only when chosen; **needs a parameter** (approval). An all-pass Hilbert pair gives |x + jH(x)|, flat for a single sine at any frequency, so bass doesn't modulate the gain at 2f with short RMS sizes [2]. Test: 40 Hz sine, 10 dB GR, attack 1 ms, release 50 ms: THD with the new detector at least 10 dB below the one-pole's.

**P6-COMP-8. A true-peak margin for Comp's output limiter.** Kind: quality. Priority: low. Effort: S. **Changes output** (Limit output on). No parameter (Limit uses 0.05 dB). Model: up to 0.14 dBTP over on bright noise at +12 dB. Test: Limit's 8x reference meter on the dense-mix test at Comp's settings: ≤ 0.0 dBTP + 0.1 dB.

**P6-COMP-9. Peak/RMS crest blend detector (Kotelnikov, Cubase).** Kind: feature. Priority: low. Effort: M. **Needs a parameter** (approval); default keeps today's detector, so bit-exact for old projects. Two detectors (peak and the RMS one), level = RMS + crest weight × (peak − RMS) in dB [19], [22]. Test: model in Python first; the default renders bit-identical.

## 7. Sources

1. D. Giannoulis, M. Massberg, J. D. Reiss, "Digital Dynamic Range Compressor Design: A Tutorial and Analysis", JAES 60(6), 2012: https://www.eecs.qmul.ac.uk/~josh/documents/2012/GiannoulisMassbergReiss-dynamicrangecompression-JAES2012.pdf
2. U. Zölzer (ed.), DAFX, 2nd ed., ch. 4 (dynamics processing, RMS and envelope detection), Wiley 2011: https://www.dafx.de/DAFX_Book_Page_2nd_edition/index.html ; quadrature envelope: J. O. Smith, "Analytic signals and Hilbert transform filters": https://ccrma.stanford.edu/~jos/st/Analytic_Signals_Hilbert_Transform.html
3. Sound on Sound, "Compression made easy" (program-dependent release in the 1176 and SSL): https://www.soundonsound.com/techniques/compression-made-easy
4. A. Simper (Cytomic), "Linear trapezoidal integrated SVF": https://cytomic.com/files/dsp/SvfLinearTrapOptimised2.pdf ; V. Zavalishin, The Art of VA Filter Design: https://www.native-instruments.com/fileadmin/ni_media/downloads/pdf/VAFilterDesign_2.1.0.pdf
5. M. Vicanek, "Matched second order digital filters": https://vicanek.de/articles/BiquadFits.pdf
6. FabFilter Pro-C 2 help, lookahead and hold: https://www.fabfilter.com/help/pro-c/using/advancedsettings ; Pro-C 3 product page: https://www.fabfilter.com/products/pro-c-3-compressor-plug-in
7. JUCE `dsp::Oversampling` reference: https://docs.juce.com/master/classjuce_1_1dsp_1_1Oversampling.html
8. G. Luff (Signalsmith Audio), "Designing a straightforward limiter": https://signalsmith-audio.co.uk/writing/2022/limiter/
9. ITU-R BS.1770-5, Annex 2 (true-peak): https://www.itu.int/rec/R-REC-BS.1770
10. Output, best compressor plugins 2026: https://output.com/blog/best-compression-plugins
11. Dubspot, best compressor plugins 2026: https://blog.dubspot.com/plugins/best/compressor
12. Production Expert, why professionals use stock plugins: https://pro-tools-expert.squarespace.com/production-expert-1/why-professionals-use-stock-plugins
13. Production Expert, favourite FabFilter plugin poll: https://www.production-expert.com/production-expert-1/favourite-fabfilter-audio-plugin-poll-the-results
14. FabFilter Pro-C 3 styles and character: https://www.fabfilter.com/help/pro-c/using/styleandcharacter
15. Universal Audio, 1176 Classic Limiter Collection manual/page: https://www.uaudio.com/uad-plugins/compressors-limiters/1176-classic-limiter-collection.html
16. Waves SSL G-Master Buss Compressor: https://www.waves.com/plugins/ssl-g-master-buss-compressor
17. Universal Audio, Teletronix LA-2A collection: https://www.uaudio.com/uad-plugins/compressors-limiters/teletronix-la-2a-leveler-collection.html
18. Apple, Logic Pro Compressor: https://support.apple.com/guide/logicpro/compressor-lgcef1f3d5b4/mac
19. Tokyo Dawn Records, TDR Kotelnikov: https://www.tokyodawn.net/tdr-kotelnikov/
20. Klanghelm DC1A: https://klanghelm.com/contents/products/DC1A/DC1A.php
21. Ableton Live audio effect reference (Compressor, Glue Compressor): https://www.ableton.com/en/manual/live-audio-effect-reference/
22. Steinberg Cubase Compressor (Analysis, peak/RMS): https://www.steinberg.help/r/cubase-pro/13.0/en/cubase_plug_in_reference/topics/dynamics/compressor_r.html
