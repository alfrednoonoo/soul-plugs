# Soul FIR: Phase 6 DSP review

Code read: `plugins/fir/src/SpectralEngine.cpp` and `.h` (the per-frame engine: modes, Adaptive tracker, Resonance), `FirDsp.cpp` (engine swaps on a worker, crossfade), `FirShared.h` (sizes), and from `fancy-core`: `StftFrames.h` (framing, windows, staging), `Compression.h`. Design note: `docs/fir.md` (Engine, Modes, Q2.7 Resonance and CPU stability, Wave 1 and Wave 2 "As built"). CPU: `docs/measurements/fir.txt`, `fir-q27.txt` (paced runs: EQ 1.99x, Gate 2.43x, Compressor 2.32x, Resonance 2.42x, Subtract 1.84x, Convolve 0.91x Comp, all at FFT 4096), `fir-adaptive.txt`; head-to-head with Bertom Denoiser Classic in `docs/research/bench-2026-11-17.md` (mean 1.98 %, p99 16.5 %, **worst block 97.7 %**). Earlier research: market report §9; `docs/enhancements.md` §8 (all FIR items built: Adaptive, Resonance, tilt, learned curves, depth nodes, ratio curve, Mid/Side, EQ dynamics). `core.md` covers `StftFrames` and the FFT.

## 1. What ours does

| # | Block | Where | Cost / latency |
|---|---|---|---|
| 1 | Input: written per sample into the frame rings, as L/R or as Mid/Side (Wave 2), plus two key channels (sidechain); a mono bus frames one channel only and keys are transformed only when present (`:1101-1105`, `:1133-1134`) | `SpectralEngine.cpp:1140-1154` | 4 ring writes per sample, keys written as zeros when there is no key |
| 2 | Framing: STFT at 75 % overlap (hop N/4), sqrt-Hann (Normal, latency N) or an asymmetric pair (Low latency, N/2); sizes 128 to 32768; from 8192 up a frame's work runs in six stages spread over half a hop, adding N/8 | `StftFrames.h`; `SpectralEngine.cpp:55-60`, `:1092-1129` | latency N or N/2 (+N/8 staged) |
| 3 | Transforms: **`juce::dsp::FFT` real-only, one channel at a time** (the single-channel path of `StftFrames`): per hop 2 forward + 2 inverse for stereo, plus 2 forward for a key | `StftFrames.h:215`, `:221`, `:298`; `SpectralEngine.cpp:247-249`, `:1061-1089` | on Windows JUCE's scalar fallback, with a spin lock and, at 32768, heap scratch (`core.md` §2) |
| 4 | Levels: per bin power, `10·log10`, loudest within ±2 bins (Gate, Compressor) | `:159-178` | 1 `log10` per bin per channel per hop |
| 5 | EQ: mask = `pow(10, curve/20)` per bin, **every frame**, though the curve changes only when its version does | `:715-721` | 1 `pow` per bin per channel per hop |
| 6 | Gate: open/floor target per bin, one-pole per hop; reduction display `−20·log10` per bin | `:722-745` | 1 `log10` (display) per bin per channel per hop, plus the levels' |
| 7 | Compressor: Comp's gain computer per bin (ratio curve optional), follower in dB per hop, `pow` per bin | `:746-783` | 1 `pow` + 1 `log10` (levels) per bin |
| 8 | Subtract: signal power smoothed over ±(Smoothing × 100 Hz) by a **direct sum per bin** (up to 65 bins each), decision-directed Wiener gain with a floor, release per hop; noise from the learned profile, the Adaptive tracker (Phase 2.1 A: optimally smoothed minimum statistics with bias correction, sub-window minima), both, or the key | `:788-870`, tracker `:430-600` | O(bins × width) per frame: at 4096 and Smoothing 0.3, 2049 × 53 adds per channel per hop |
| 9 | Resonance (Q2.7): its own detector, reduction and tilt per bin, linked stereo | `:600-700` (state), `:784-787` | 1.04x Compressor mode |
| 10 | Reduce artifacts: mask smoothed across bins by [1/4, 1/2, 1/4] (a Hann lag window on its impulse response) | `docs/fir.md` "Engine" | per bin |
| 11 | Apply: complex spectrum × real mask, Listen `X(1 − G)`, inverse, windowed overlap-add | `:1061-1072` | |
| 12 | Convolve L/R: left block convolved with the right block (2N FFT, overlap-add), to both outputs | `:1089` | 0.91x Comp |
| 13 | Size / Low latency / Convolve changes: a new engine built on a worker, run beside the old until its output is real, 20 ms crossfade, old one freed on the worker | `FirDsp.cpp` | no allocation on the audio thread for the swap |

## 2. Usual and best methods

| Block | Ours | Usual method | Best known method | Verdict | Source |
|---|---|---|---|---|---|
| STFT framing | WOLA, sqrt-Hann, 75 % overlap; asymmetric low-latency pair | WOLA with sqrt-Hann at 50-75 % | the same; asymmetric windows for low delay (Mauler and Martin) | best | [1], [2] |
| Real FFTs of two channels | one real FFT per channel | pack two real signals into one complex FFT | the paired path (two channels per complex FFT), which `StftFrames` already has for Soul EQ | **should change** (P6-FIR-2) | [3], `StftFrames.h` paired path |
| FFT engine on Windows | JUCE fallback, scalar | vendor FFT (IPP, vDSP) or pffft | SIMD FFT; ours: `ComplexFft` (4.4x JUCE's at 4096) | **should change** (P6-FIR-1, with `core.md` P6-CORE-3) | `core.md` |
| Frame work in one callback | all at once below 8192, staged from 8192 | all at once | spread the frame's FFTs over the hop (costs latency) or run them on a worker with a fixed extra delay | **should change** for the worst block (P6-FIR-3) | [4], bench (worst block 97.7 %) |
| Noise estimate | learned profile; Adaptive: Martin's minimum statistics with optimal smoothing and bias correction | minimum statistics or MCRA | MMSE-based (Gerkmann-Hendriks "unbiased MMSE" noise PSD) tracks rising noise faster | fine (Adaptive 1.13x Learned, residual 38.6 vs 37.4 dB²) | [5], [6] |
| Suppression rule | decision-directed Wiener, floor, smoothing in time and frequency | Wiener or spectral subtraction | DD Wiener (Ephraim-Malah); log-MMSE for less musical noise; ML for voices | fine; ML out of scope | [7], [8] |
| Frequency smoothing of the signal power | direct sum per bin | moving average | running sum (O(bins)) | **should change** (P6-FIR-5) | |
| Mask time aliasing | Reduce artifacts' [1/4, 1/2, 1/4] kernel | none, or zero-padding | smoothing the mask (= windowing its impulse response) or zero-padded frames | fine | [1] |
| EQ mode's mask | recomputed every frame | | recompute only when the curve changes | **should change** (P6-FIR-4) | |
| Level-independent release | per-hop coefficient from the hop's length | per frame (depends on N) | ours | best | `docs/fir.md` |

## 3. Performance

| # | Hot spot | Where | Estimated gain | Output |
|---|---|---|---|---|
| a | JUCE's fallback FFT on Windows (scalar, a spin lock per call, heap scratch at 32768) for every frame | `StftFrames.h:215`, `:221`, `:298` | the transforms are most of FIR's cost (Convolve, almost all FFT, is 0.91x Comp); `ComplexFft` measured 4.4x faster at 4096: an estimated 40-60 % of FIR on Windows | changes output on Windows (rounding); old path kept |
| b | One real FFT per channel: 4 transforms per hop for stereo, 6 with a key | `:247-249`, `:1061-1072` | the paired path does two channels in one complex transform: half the transforms | changes output (rounding) |
| c | All of a frame's work in one callback below 8192 | `SpectralEngine.cpp:55-60`, `:1129-1158` | at 4096 and 128-sample blocks, one callback in eight carries 4 FFTs plus the mask: p99 16.5 %, worst 97.7 % in the bench | staging changes latency (+N/8), so changes output timing: a new default, old projects keep theirs |
| d | EQ: 2049 `pow` per channel per frame with an unchanged curve | `:719-720` | cache the linear mask, recompute on a curve version change or when the smoothing of a moving curve is active | bit-exact |
| e | Gate's reduction display: `log10` per bin per frame | `:742-743` | keep the min gain per column, convert per column (`log10` is monotonic) | bit-exact (display values identical) |
| f | Gate: per-bin `log10` levels compared with dB thresholds | `:178`, `:731-732` | compare linear power with `10^(thr/10)`, cached per curve version (with the bisection rule of `gate.md` for exactness) | bit-exact with that rule |
| g | Subtract: the ±halfWidth sum per bin (`:807-818`) | `:807-818` | O(bins × 2·halfWidth) to O(bins): up to 65x fewer adds; about 0.1-0.2 % at 4096 | changes output (summation order); old path kept |
| h | Compressor: `pow` per bin even when a bin's envelope is exactly 0 | `:776` | skip when `changeDb == 0` (`pow(10, −0/20)` is exactly 1) | bit-exact |
| i | Key rings written with zeros every sample when there is no key (their transforms are already skipped: `frameKey`, `:1101-1105`, `:1134`) | `:1145-1146`, `:1152-1153` | two ring writes per sample | bit-exact |

Already good: engine swaps are built and freed on a worker; release times are independent of the FFT size; the Adaptive tracker's costly part (M(D)) is computed once per frame (`fir-adaptive.txt`: 1.91x → 1.13x); Resonance shares the levels.

## 4. The leaders

Who is most used: for spectral noise reduction, iZotope RX is the standard, with Waves Clarity Vx, Cedar DNS One and Sonnox Restore named after it [9], [10]; for resonance suppression oeksound soothe2/3, Smooth Operator and others [11]; for sidechain spectral ducking Wavesfactory Trackspacer [12]; FabFilter Pro-Q 4's spectral dynamics overlap with Gate and Compressor. Free: Bertom Denoiser Classic (measured against ours [13]). Market report §9 has the detail; this section adds how they work and where ours stands after Phase 4.

### Paid

| Plugin | Why most used | What sets it apart | How (documented / inferred) | Ours |
|---|---|---|---|---|
| iZotope RX Spectral De-noise | the industry standard [9] | algorithms of rising quality and latency; Adaptive mode; learned profile; artifact control | documented [14] | equal on learned + Adaptive + artifact control; **missing**: higher-quality offline algorithms (P6-FIR-7) |
| Waves Clarity Vx | the ML vocal cleaner [10] | a neural network separating voice from noise, real time | documented by Waves (not fetched) | missing: out of scope (no ML dependency) |
| oeksound soothe2 / soothe3 | the resonance-suppression standard [11] | dynamic per-band suppression of resonances relative to the spectrum's shape; soothe3 adds zero latency | documented in outline by oeksound; latency measured by users [12] | equal in function (Resonance mode, Q2.7); **worse** on latency (N or N/2 against a zero-latency mode) |
| Wavesfactory Trackspacer | the sidechain ducking standard [12] | about 32 bands from the sidechain's spectrum; light CPU | users' description [12] | better resolution (per bin), heavier CPU |
| FabFilter Pro-Q 4 spectral dynamics | in every EQ list | spectral dynamics per EQ band, with Threshold and Ratio | documented by FabFilter (`eq.md`) | equal (Gate, Compressor modes; Soul EQ's spectral dynamics, Wave 3) |

### Free

| Plugin | Why most used | What sets it apart | How | Ours |
|---|---|---|---|---|
| Bertom Denoiser Classic | pay what you want, often recommended | zero latency, six band expanders | measured: not FFT-based, 0 latency, 0.53x Comp [13] | better on transparency (flat, THD −118 dB vs −48 dB at 100 Hz); **worse** on latency and CPU (2.42x Comp, worst block 97.7 % vs 20.6 %) |

## 5. Common mistakes

| Mistake | Why it matters | Ours | Source |
|---|---|---|---|
| Windows that don't satisfy COLA at the hop used | amplitude modulation at the hop rate | OK: sqrt-Hann at 75 %; the low-latency pair reconstructs exactly | [1], `docs/fir.md` |
| Arbitrary per-bin gains with no care for circular wrap | time-aliasing (pre-echo and smear) | OK: Reduce artifacts' mask smoothing (on by default) | [1] |
| Musical noise from plain spectral subtraction | isolated tonal bursts | OK: DD Wiener, smoothing in time and frequency, a floor; residual variance 37.4 vs 98.4 dB² | [7], `fir.txt` |
| Attack and release defined per frame, so they change with N | settings don't transfer between sizes | OK: per hop from its length (1963 ms for 2000 ms at 1024 and 8192) | `fir.txt` |
| Latency not reported, or wrong in one mode | misaligned tracks | OK: reported per size and mode, tested by impulse | `docs/fir.md` |
| Levels not calibrated (window gain ignored) | thresholds mean different things at each size | OK: calibrated so a sine reads its dBFS | `docs/fir.md` |
| A noise profile that breaks when N changes | re-learning needed | OK: stored on a fixed grid | `docs/fir.md` |
| Allocation or locks inside the FFT on the audio thread | dropouts | **MISTAKE** on Windows: JUCE fallback's spin lock always, heap at 32768 (`StftFrames.h:215`, `:221`, `:298`) | `core.md` §2 |
| All of a frame's work in one callback | CPU spikes, dropouts at small buffers | **MISTAKE** (perf) below 8192: worst block 97.7 % in the bench | bench-2026-11-17 |
| A size change that glitches | clicks | OK: built on a worker, warmed, crossfaded | `docs/fir.md` |
| Denormals in per-bin states during silence | CPU spikes | OK: FTZ in `processAudio`; floors at 1e-20 | |

## 6. Proposed Phase 6 items

**P6-FIR-1. Transforms on the suite's own FFT (no lock, no heap).** Kind: performance and real-time correctness. Priority: high. Effort: M (as part of `core.md` P6-CORE-3). **Changes output** on Windows (rounding); old projects keep the JUCE path through the DSP revision; the Mac keeps vDSP and stays bit-exact. No dependency. Expected: an estimated 40-60 % of FIR's CPU on Windows, and no allocation at 32768. Test: null against today's below −120 dB at each size; an allocation-counting test at 32768; the paced CPU rows.

*Step 4*, with CORE-3.

**P6-FIR-2. Two channels per complex transform (the paired path).** Kind: performance. Priority: high. Effort: M. **Changes output** (rounding); old path kept. `StftFrames`' paired path (built for Soul EQ) does L and R in one complex FFT; keys likewise. Expected: half the transforms, on top of P6-FIR-1. Test: as P6-FIR-1.

*Step 4*, with P6-FIR-1 (it changes rounding).

**P6-FIR-3. Spread a frame's work over the hop at every size from 1024.** Kind: performance (worst-case). Priority: high. Effort: M. **Changes output timing** (latency + N/8 at those sizes) for new instances only; old projects keep today's latency. No parameter. The six-stage staging already exists from 8192 up (`SpectralEngine.cpp:55-60`). Expected: the worst callback at 4096 and 128-sample blocks falls from one-in-eight carrying the whole frame to about a sixth of it (p99 from 16.5 % to about 4 %). Test: FancyBench's p99 and worst block on the Bertom test; the latency tests at the new values. Also closes the open "FIR's 98 % bench block" re-run in `docs/PROGRESS.md`.

*Not in step 3*: it changes latency (approved for new instances, decision 5); it goes with the transforms in step 4.

**P6-FIR-4. EQ mode: build the linear mask only when the curve changes.** Kind: performance. Priority: medium. Effort: S. **Bit-exact.** §3 d. Test: EQ-mode legacy render identical; CPU row "EQ 4096".

*As built* (1 December 2026, every project): EQ mode keeps each domain's linear gains and works them out again only after `refreshCurve` has taken a new curve (a flag set there). Test: `tests/FirP6Tests.cpp` renders against a frozen v1.7.4 engine (`tests/LegacyFirV174Engine.*`): fourteen cases (every mode, Mid/Side, mono, low latency, the staged sizes, Convolve L/R; keys present, absent and coming and going; Listen; the curves changed half-way), at 64 and 1000-sample blocks, audio and the display's reduction columns identical. CPU (`fir p6 cpu`, run 46561627384, median of five, 48 kHz, 128 samples, stereo, 4096, FIR-4 and FIR-6 together), Windows then the Mac runner: EQ 0.903 % to 0.734 % (−19 %) and 0.344 % to 0.257 % (−25 %); Gate −11 % and −6 %; Compressor −4 % and −6 %; Subtract 0.986 % to 0.844 % (−14 %) and 0.583 % to 0.368 % (−37 %); Resonance unchanged (0 % and +5 %, within run-to-run spread).

**P6-FIR-5. Subtract's frequency smoothing as a running sum.** Kind: performance. Priority: medium. Effort: S. **Changes output** (summation order, in double: differences around 1e-16 relative); old path kept. §3 g. Test: residual variance and sine change as today's within 0.1 dB² and 0.01 dB; CPU row "Subtract".

*Step 5* (changes rounding).

**P6-FIR-6. Small bit-exact savings: Gate and Compressor display and levels, the Compressor `pow` at 0 dB, no key writes without a key.** Kind: performance. Priority: medium. Effort: S. **Bit-exact.** §3 e, f, h, i. Test: legacy renders of every mode.

*As built* (1 December 2026, every project): Gate's and Subtract's display keep each column's lowest gain and convert it once after the frame (the conversion never rises as the gain does, so the columns read the same to the bit); Compressor's and Resonance's gains skip `pow` at exactly 0 dB; the key's two input rings aren't written while there is no key, and when it comes back the samples it missed are made zeros (`StftFrames::clearRecentInput`), as they would have been written. Test: as P6-FIR-4. §3 f, built later (1 December 2026, run 46639577123): Gate mode compares each bin's detector power with the smallest float power whose level (`levelDbOf`, the same expression as before) reaches its threshold (`smallestLoudestAt`: a guess from `pow`, a doubling search, then halving; about 8 `log10`s), worked out again only for bins whose threshold changed; Compressor mode takes its dB from the same powers. Tests: two more Gate renders (mono with a key; 8192 staged, low latency) and the edge checked eight floats each way for 1010 thresholds at six scales. CPU, all of FIR's Phase 6 against v1.7.4, Windows then the Mac runner: Gate 1.281 % to 1.091 % (−15 %) and 0.535 % to 0.400 % (−25 %); a curve change costs about 8 `log10`s per changed bin, once.

**P6-FIR-7. An offline-quality option for Subtract (log-MMSE rule, longer smoothing).** Kind: quality / feature. Priority: low. Effort: M. **Needs a parameter** (approval); default keeps today's rule. RX offers higher algorithms for rendering [14]; the log-spectral amplitude estimator (Ephraim-Malah 1985) gives less musical noise than Wiener at the same reduction [8]. Model in Python on a noisy recording first. Test: residual variance at least 20 % lower than today's at the same reduction, sine change under 0.1 dB.

*Deferred to step 6* (parameter).

**P6-FIR-8. A zero-latency Resonance option.** Kind: feature. Priority: low. Effort: L. **Needs a parameter** (approval). soothe3 has one [12]: drive minimum-phase dynamic bell filters (as Soul EQ's dynamic bands) from the STFT's detector, so the audio path has no frame delay; only the detection lags. Model first (how much the detector's lag lets resonances through).

*Deferred to step 6* (parameter).

## 7. Sources

1. J. B. Allen, L. R. Rabiner, "A unified approach to short-time Fourier analysis and synthesis", Proc. IEEE 65(11), 1977: https://ieeexplore.ieee.org/document/1455106 ; J. O. Smith, Spectral Audio Signal Processing (WOLA): https://ccrma.stanford.edu/~jos/sasp/Weighted_Overlap_Add.html
2. D. Mauler, R. Martin, "A low delay, variable resolution, perfect reconstruction spectral analysis-synthesis system for speech enhancement", EUSIPCO 2007: https://www.eurasip.org/Proceedings/Eusipco/Eusipco2007/Papers/c3l-d02.pdf
3. J. O. Smith, "Two real FFTs for the price of one complex FFT" (Mathematics of the DFT): https://ccrma.stanford.edu/~jos/mdft/
4. E. Battenberg, R. Avižienis, "Implementing real-time partitioned convolution algorithms on conventional operating systems", DAFx 2011: https://www.dafx.de/paper-archive/2011/Papers/43_e.pdf
5. R. Martin, "Noise power spectral density estimation based on optimal smoothing and minimum statistics", IEEE TSAP 9(5), 2001: https://ieeexplore.ieee.org/document/928915
6. T. Gerkmann, R. C. Hendriks, "Unbiased MMSE-based noise power estimation with low complexity and low tracking delay", IEEE TASLP 20(4), 2012: https://ieeexplore.ieee.org/document/6095322
7. Y. Ephraim, D. Malah, "Speech enhancement using a minimum mean-square error short-time spectral amplitude estimator", IEEE TASSP 32(6), 1984: https://ieeexplore.ieee.org/document/1164453
8. Y. Ephraim, D. Malah, "Speech enhancement using a minimum mean-square error log-spectral amplitude estimator", IEEE TASSP 33(2), 1985: https://ieeexplore.ieee.org/document/1164550
9. Music Production Wiki, noise reduction plugins: https://musicproductionwiki.com/articles/best-noise-reduction-plugins
10. Production Expert, why there's no such thing as a best de-noise plug-in: https://www.production-expert.com/production-expert-1/why-theres-no-such-thing-as-a-best-de-noise-plug-in
11. Rysup Audio, best resonance suppression plugins 2026: https://rysupaudio.com/blogs/news/best-resonance-suppression-plugins-2026-soothe-2-vs-smooth-operator-pro-vs-silk-vocal-vs-rysupsmooth
12. Dubspot, soothe3 review: https://blog.dubspot.com/oeksound-soothe3-2026 ; KVR, Trackspacer thread: https://www.kvraudio.com/forum/viewtopic.php?p=8973319
13. Our head-to-head: `docs/research/bench-2026-11-17.md`, "Spectral noise reduction, 18 dB"
14. iZotope RX Spectral De-noise manuals: https://s3.amazonaws.com/izotopedownloads/docs/rx9/en/spectral-de-noise/index.html
