# Soul EQ: Phase 6 DSP review

Scope: `plugins/eq/src/` and the shared code it uses: `fancy-core/include/fancy/dsp/MatchedFilters.h` with `fancy-core/src/MatchedFilters.cpp`, `StftFrames.h`, `ComplexFft.h`, `Smoother.h`, `Saturation.h` (Character) and `Analyzer.h` with `fancy-core/src/Analyzer.cpp`. Every claim about our code was checked by reading it; line numbers are for the files as they are on 29 November 2026. Python checks were run in a scratch directory, not in the repo.

## 1. What ours does

Signal order, per 512-sample chunk (`EqDsp::process`, `plugins/eq/src/EqDsp.cpp:962-977`; `processChunk`, `:781-960`):

1. **Input guard and dry delay.** Non-finite input samples are zeroed; the input goes into a ring delayed by the active latency for bypass (`EqDsp.cpp:793-814`). The ring index is a `%` per sample (`:807`, `:810`).
2. **Spectral stage (only while a band is Spectral).** `eq::SpectralStage` (`EqSpectral.cpp`): STFT of 1024 points at 44.1/48 kHz (doubling with rate, `EqSpectral.h:33-41`), square-root Hann both ways, hop N/4, latency N = 1024 (21.3 ms) (`StftFrames.h:59-110`). Each bin's level is the 3-bin power sum, calibrated so a sine reads its RMS (`EqSpectral.cpp:85-113`, `:244-249`), converted with a fast `powerToDb` (`:44-53`). Per band and per bin: the band's gain computer (6 dB knee, Reach), per-bin attack/release per hop, weighted by the band's normalised shape (`:254-384`), summed in dB per domain, applied with a fast `dbToGain` (`:33-40`, `:386-429`). Two channels share one complex FFT each way (`analysePair`/`synthesisePair`, `StftFrames.h:231-292`) on `fancy::dsp::ComplexFft`, our own SSE radix-4 Stockham FFT on Windows and vDSP on the Mac (`ComplexFft.h:11-16`, `:139-217`). Measured: four spectral bands 1.257 % on Windows, over the 1 % target (`docs/eq.md:640`).
3. **Detectors for dynamic bands** (`runDetectors`, `EqDsp.cpp:253-400`). Per dynamic band: a matched band pass used twice (4th order) for bells and notches, or a 2nd-order low/high pass for shelves (`:276-303`), TDF-II in double per sample (`:342-350`), a 5 ms mean-square (`:115`, `:352-353`), the larger of L and R for Stereo. The gain computer (log10, soft knee, Reach, Range) runs every 8 samples from a free-running clock, so results don't depend on block size (`:21-24`, `:359-385`). The detector hears the input before the EQ (feed-forward), or the sidechain. Not run for bands that are static and settled (`:267-271`), but their change arrays are still zero-filled every chunk (`:269`). Measured: 8 dynamic bells 0.979 % against 8 static 0.399 % (`docs/measurements/eq-dynamic.txt`).
4. **Minimum-phase path** (`filterBlock`/`filterChunk`, `EqDsp.cpp:716-779`). Always in chunks of at most 16 samples (`stepSamples`, `EqDsp.h:24`), whether or not anything moves. At each 16-sample boundary `updateBands` (`:549-614`) smooths log-frequency, gain and log-Q with 20 ms one-pole smoothers at the step rate, adds the dynamic change, redesigns moving bands with `eq::design`, and ramps the coefficients linearly over the 16 samples (`setCoefficients`, `:196-221`). Filters are cascades of **transposed direct form II** biquads in double (`runBand`, `:638-714`), sections outer, channels inner, samples innermost (good cache use). Mid/Side bands convert the work buffer to M/S and back only when needed (`:725-762`). Type, slope or on/off changes fade the band out over 10 ms, snap, and fade back (`:564-576`, `:702-711`).
   - **Filter design** (`MatchedFilters.cpp`): an analog prototype per section, poles mapped by impulse invariance (`mapPoles`, `:56-65`), numerator magnitude-matched after Vicanek (bell `:84-97`, band pass `:138-154`, high pass `:128-136`), a low pass matched at DC, Freq (held in 0.6-0.7 Nyquist) and 0.9 Nyquist (`:102-126`), shelves matched at DC, w and Nyquist (`:172-204`), Butterworth cascades for slopes up to 8th order and Brickwall 16th order (`:244-309`). Freq is clamped to 0.48 fs (`:13`, `:368`). Measured worst error below 20 kHz at 44.1 kHz: 0.42 dB for an 18 kHz +6 dB bell (`docs/measurements/eq.txt`).
   - **Cost.** 8 bands 0.159 %; 24 bells 0.78-0.94 %; 24 Brickwall cuts (8 sections each) 5.03 % (`docs/measurements/eq.txt`, `eq-q24.txt`, `eq-w2.txt`). Latency 0.
5. **Oversampling, optional 2x/4x.** `juce::dsp::Oversampling` with polyphase IIR half-band stages, integer latency (`EqDsp.cpp:76-93`); the band filters run at the higher rate. 8 bands: 0.46 % at 2x, 0.94 % at 4x; latency 5 and 6 samples (`docs/measurements/eq.txt`).
6. **Linear-phase path** (`LinearPhase.cpp`). A worker thread multiplies every band's matched magnitude at each of L/2+1 bins (`:166-240`), inverse-FFTs it, centres it and applies a **Blackman window over the full length** (`:253-262`), then splits it into 16 partitions (`:264-273`). The convolver is a uniformly partitioned overlap-save (UPOLS) with a frequency-domain delay line of 16 partitions (`:301-325`, `:438-490`), routings for one, two (L/R or M/S) or four (matrix) FIRs (`:161-162`, `:401-436`). A new design crossfades over one partition (`:470-489`). FFTs are **`juce::dsp::FFT`** (`:39-40`), which on Windows is JUCE's own fallback engine. Lengths 2048-16384 at 44.1/48 kHz, scaled with rate (`:15-23`); latency L/2 + L/16: 1152 to 9216 samples (`:81-84`). Cost 0.51-0.60 % (`docs/measurements/eq.txt`).
7. **Character** (`runCharacter`, `EqDsp.cpp:993-1046`): Sature's soft curve with first-order ADAA, Subtle symmetric at -9 dB drive, Warm asymmetric at -3 dB with a 5 Hz DC blocker, at the processing rate; a 10 ms crossfade on change. Clean returns at once. Warm adds 0.196 % (`docs/measurements/eq-w2.txt`). No oversampling unless the user picks it.
8. **Output** (`EqDsp.cpp:906-959`): Gain and Output smoothed 20 ms, auto-gain trim (static curve's pink-weighted power over 96 log points, `:1051-1107`, recomputed only when bands change), band solo (a band pass on the latency-aligned dry, `:939-955`), soft bypass against the delayed dry, the config-switch fade.
9. **Analyzer** (off the audio thread; `fancy-core/src/Analyzer.cpp`). The audio thread pushes the chosen channel (Mid, Side, L, R) into a lock-free FIFO (`EqProcessor.cpp:460-500`). The UI thread windows (Blackman-Harris or Hann), zero-pads 2x, FFTs with `juce::dsp::FFT`, scales by the window sum (`Analyzer.cpp:46-59`, `:90-119`), smooths **in dB** per hop (`:113-117`), adds an optional 4.5 dB/oct tilt about 1 kHz (`:108-112`), and draws the **largest bin** under each pixel (`:143-157`).
10. **EQ Match** (off the audio thread; `EqMatch.cpp`). Long-term average spectra on a 1/48-octave grid with silence gating, a smoothed difference, then greedy placement of bells and shelves refined by Levenberg-Marquardt with a gain penalty (`EqMatch.cpp:227-300`, `:662-792`). The fit of the test's six-band EQ: 0.129 dB RMS (`docs/measurements/eq-q24.txt`).

## 2. Usual and best methods

| Block | Ours | Usual method | Best known method | Verdict | Source |
|---|---|---|---|---|---|
| Band filter design | Impulse-invariant poles, magnitude-matched zeros (Vicanek), analog prototypes | RBJ cookbook bilinear biquads, which cramp near Nyquist | Magnitude matching (Vicanek; Orfanidis' prescribed Nyquist gain), or oversampling | best | [1], [2], [3] |
| Filter topology | TDF-II, double | TDF-II or DF-I biquad in double | TPT/SVF (Simper, Zavalishin) for modulation and low-frequency precision; DF-I under modulation; TDF-II is the weakest of the three when coefficients move | fine (should change only if a moving-band artefact is heard) | [4], [5], [6], [7] |
| Coefficient update | Smoothed params (20 ms), redesign every 16 samples, linear coefficient ramp | Per-block or per-N-sample redesign with ramp | Per-sample SVF g/k from a cheap tan approximation; or ramps in a topology whose state is not scaled by the coefficients | fine | [4], [6] |
| Precision | Double everywhere in the band path | Double for biquads (single loses low-frequency accuracy in DF forms) | Double, or single-precision SVF | best | [5] |
| SIMD | None: one channel at a time, scalar double | Many commercial EQs vectorise channels or sections | Process L and R of a Stereo band as one `__m128d` (two lanes); or several bands' sections in parallel form | should change | [8] (inferred for commercial) |
| Block structure | 16-sample chunks always | Whole block when nothing moves | Whole block when settled, chunks only while moving | should change | ours |
| Oversampling | JUCE polyphase IIR half-band, 2x/4x, whole EQ | Polyphase IIR or FIR half-band | Matched design makes it mostly unnecessary for the linear bands; it helps only Character | fine | [1], [9] |
| Dynamic EQ detector | Feed-forward, 4th-order band pass (or LP/HP), 5 ms mean square, gain computer every 8 samples, attack/release on the dB change | Band-pass detector, RMS or peak, ballistics on gain | Same; some add a sidechain filter offset and lookahead | best | [10], [11] |
| Spectral dynamics | STFT 1024, sqrt-Hann, hop N/4, per-bin gain computer, shared complex FFT for two channels | STFT with Hann/sqrt-Hann at 75 % overlap | Same; Pro-Q 4 runs spectral bands linear-phase with about 100 ms of latency | best on latency (21 ms vs ~100 ms) | [12], [13] |
| Linear-phase FIR design | Sampled magnitude at L/2+1 bins, IFFT, Blackman over L | Frequency sampling and a window | Same family; a longer FIR is the only real fix for low-frequency resolution (Pro-Q's lengths reach 66560 samples of latency) | fine (window could be lighter, see P6-EQ-6) | [12], [14] |
| Linear-phase convolution | UPOLS, 16 partitions of L/16, FFT 2·L/16 | UPOLS | Non-uniform partitioning (Gardner; Garcia; Wefers) for the same latency at less CPU; or a single large partition when latency allows | fine | [15], [16] |
| FFT engine (linear phase) | `juce::dsp::FFT`: JUCE's fallback on Windows | pffft, vDSP, IPP | pffft/IPP/vDSP; our own `ComplexFft`/`RealFft` already exist | should change | [17], [18] |
| Analyzer | BH or Hann, 2x zero-pad, window-sum calibration, dB-domain smoothing, max per pixel, 4.5 dB/oct tilt | Same; power averaging is the textbook choice | Power-domain averaging, fractional-octave smoothing, peak per pixel | fine (two small notes in §5) | [12], [19] |
| EQ Match | LTAS on 1/48 oct, smoothed difference, bands fitted by LM | Pro-Q: fits real EQ bands; Ozone: smoothed FIR curve | Fit editable bands (ours, Pro-Q) | best | [12], [20] |
| Character | Soft curve with ADAA, DC blocker | Static waveshaper, often oversampled | ADAA (Parker et al.) or oversampling | best | [21] |

**Topology (should change only on evidence).** KVR's consensus is that TDF-II "typically breaks" under parameter modulation more than DF-I, and that a trapezoidal SVF should be the default when coefficients move [6], [7]. Ours ramps TDF-II coefficients over 16 samples after 20 ms smoothing, and passes `automation sweeps are click-free` (`docs/eq.md:126`). The risky case is a dynamic band with a very short attack: the change is added to the gain without smoothing (`EqDsp.cpp:607`), so a 0.01 ms attack can move a bell by its whole Range within one 16-sample ramp. The matched poles can be put into SVF form (any stable conjugate pole pair has an equivalent g and k), so a TPT implementation of the same matched responses is possible, but it changes output. I'd only do it if a fast dynamic band is heard to click or zipper; see P6-EQ-8 for the test that decides.

**SIMD.** On a Stereo band both channels run the same section with the same coefficients (`EqDsp.cpp:647-697`). Packing L and R into one `__m128d` halves the multiply count per section. With the same operation order and no FMA contraction, SSE2 double gives the same bits as the scalar SSE2 code MSVC already emits on x64, so this can be bit-exact. It matters most for Brickwall (eight sections per cut).

**Block structure.** `filterBlock` always cuts the block into 16-sample chunks (`EqDsp.cpp:771-779`), and each chunk pays `updateBands` over 24 bands, the float-to-double copy, and the loop setup for every section. When every band is settled the coefficients don't change, so the whole block can run in one pass per section.

**FFT engine.** The suite already replaced JUCE's Windows FFT for the spectral stage (`ComplexFft.h:121-132`: JUCE's fallback "cost Windows most of those features' CPU"). The linear-phase convolver still calls `juce::dsp::FFT` (`LinearPhase.cpp:39-40`, `:323`, `:352`, `:389-390`, `:454`). The JUCE forum's benchmark ordering is "PFFFT > FFTReal > Ooura FFT >>> KissFFT + JUCE FFT" [17]. Moving it to `fancy::dsp::RealFft` changes rounding, so it needs the old path for saved projects (Mac output already comes from vDSP and would be unchanged there).

## 3. Performance

| Hot spot | Where | Estimated gain | Bit-exact? |
|---|---|---|---|
| Two `std::log` per switched-on band every 16 samples, even when settled: `log (wanted.frequencyHz)` and `log (wanted.q)` are computed before the settled check | `EqDsp.cpp:586-593` | 8 bands at 48 kHz: 48 000 logs a second, about 0.5-1 ms of CPU per second, a large share of the measured 0.16 %. Cache the last input value and its log | yes |
| 16-sample chunks even when nothing moves: per chunk, `updateBands` over 24 bands, conversion to double and back, loop setup per section | `EqDsp.cpp:716-779` | 20-40 % of the static-EQ cost (estimate: per-chunk overhead against 16 samples of work) | yes, if each section still runs its samples in the same order (the arithmetic per sample is unchanged) |
| Scalar double biquads, one channel at a time | `EqDsp.cpp:652-696` | Up to about 1.7x on Stereo bands; Brickwall's 5.03 % for 24 cuts would fall towards 3 % | yes (SSE2, no FMA, same order) |
| Static bands' change arrays zero-filled every chunk: 24 × chunk doubles | `EqDsp.cpp:269` | Small (24 kB written per 128-sample block); a "zero" flag per band avoids it | yes |
| Detector channel `switch` inside the per-sample loop | `EqDsp.cpp:334-340` | Small; hoist by channel | yes |
| `%` per sample in the dry and detector delay rings | `EqDsp.cpp:807-810`, `:842-844` | Small (integer divides); wrap with a compare or a power-of-two mask | yes |
| Linear phase on JUCE's fallback FFT (Windows) | `LinearPhase.cpp:39-40` | The spectral stage's switch to `ComplexFft` was the model; expect 2-4x on the FFT share of 0.5-0.6 % | changes output (Windows only) |
| Spectral stage: whole frame in one block (extra = 0) | `EqSpectral.cpp:59` | Not a mean-cost issue; worst-block spikes every 256 samples. Fine at 1024 points | n.a. |
| Spectral stage over target on Windows (1.257 % for four bands) | `EqSpectral.cpp:254-445` | Per-bin work is already vectorisable (fast log and exp in place); the remaining cost is mostly the per-band loops over bins, which a compiler can auto-vectorise if `levelB` and `notch` branches are hoisted | yes if hoisting only |
| Denormals | `ScopedNoDenormals` in `processAudio` (`EqProcessor.cpp:445`); band states scrubbed of non-finite values (`EqDsp.cpp:694-695`) | none | n.a. |
| Work for disabled features | Character returns at once when Clean (`EqDsp.cpp:1009-1010`); spectral stage only when a band is spectral (`:172-185`); detectors skip static bands (`:267-271`) | none | n.a. |
| Oversampling wider than needed | The whole band chain runs at 2x/4x; with matched filters this mainly helps Character | Only if the user picks it | n.a. |

## 4. The leaders

Who leads: Pro-Q 3 was "far and away the most popular" FabFilter plugin in a Production Expert poll [22]; Pro-Q 4 and TDR Nova head 2026 "best EQ" lists [23], [24]. Stock EQs count because most users have them [25].

**Paid**

| Plugin | Why most used | What sets it apart | How (documented / inferred) | Ours |
|---|---|---|---|---|
| FabFilter Pro-Q 4 | Poll [22]; tops lists [23], [24] | 24 bands; Zero Latency, **Natural Phase**, Linear Phase at five resolutions (3072 to 66560 samples at 44.1 kHz); dynamic EQ; spectral dynamics; Character modes; EQ Match; instance list; slopes continuous up to 96 dB/oct plus Brickwall; per-band M/S and L/R; analyzer with collision detection and 4.5 dB/oct tilt [12], [13] | Documented: the modes and latencies [13]; spectral bands are linear-phase, about 100 ms [26]. Natural Phase is inferred to match analog magnitude and phase with low latency | Equal on bands, dynamics, M/S, Match, Character, brickwall. **Better** on spectral latency (21 ms). **Worse**: no Natural Phase; longest linear-phase length is Pro-Q's "High" (9216 samples), no "Very High"/"Maximum"; slopes stop at 48 dB/oct before Brickwall. Instance list and collision detection are out of scope by decision (`docs/enhancements.md:272-273`) |
| iZotope Ozone EQ | Ozone suite is a mastering standard [23] | Analog/digital modes, M/S, linear phase, Match EQ as a smoothed curve | Inferred from product pages | Ours equal; Match fits editable bands, which Pro-Q also does |
| Waves SSL E/G channel and Q10 | Long-standing best-sellers, in most lists [23] | Console curves (non-symmetric, gain-Q interaction) | Inferred (emulation) | Different job; Character is our nearest. No item |
| Logic Channel EQ / Linear Phase EQ | Stock in Logic | Same 8-band UI in two engines; the linear-phase one "uses a fixed amount of CPU regardless of the number of active bands" [27] | Documented [27] | Equal: our linear phase is also fixed-cost per routing (`LinearPhase.cpp:404-436`) |
| Pro Tools EQ3 | Stock in Pro Tools | 1/4/7-band variants, light CPU | Documented by Avid; nothing technical beyond that | Ours has more; no item |

**Free**

| Plugin | Why most used | What sets it apart | How | Ours |
|---|---|---|---|---|
| TDR Nova | "The usual free pick, as a free dynamic EQ" [24], [28] | **Parallel** dynamic EQ: "with the exception of the input highpass and lowpass filters, Nova's processing structure is fully parallel" [29] | Documented [29] | Ours is serial (cascade). Parallel bands interact differently; ours matches Pro-Q's serial model. No item: a serial cascade is the norm for a parametric EQ |
| TDR SlickEQ | Popular free mix EQ [23] | Three console-like curve models, output saturation | Documented by Tokyo Dawn | Character covers saturation; curve models are a feature choice, no item |
| Ableton EQ Eight | Stock in Live | 8 bands, L/R and M/S modes, optional Hi-Quality (oversampled) mode, adaptive Q | Ableton manual [30] | Ours equal or better |
| Voxengo SPAN | The common free analyzer, cited as a reference | Average and max curves, fractional-octave smoothing, slope, K-metering | Voxengo docs [19] | Our analyzer lacks octave smoothing (P6-EQ-9) |
| Logic Channel EQ | Free with Logic | Pre/post analyzer, Q-couple | Apple [31] | Equal |

## 5. Common mistakes

| Mistake | Why it matters | Ours | Source |
|---|---|---|---|
| Bilinear (RBJ) peaks and shelves cramping near Nyquist | A 16 kHz bell at 44.1 kHz is narrower and off-gain | OK: matched design, `MatchedFilters.cpp:84-204`; tested `docs/measurements/eq.txt` | [1], [3] |
| Single-precision DF biquads at low frequencies | Poles near z = 1 lose precision; noise and wrong response | OK: double, `EqDsp.h:103`, `EqDsp.cpp:662-691` | [5] |
| TDF-II under fast modulation | Transients, possible instability | OK in practice (20 ms smoothing, 16-sample ramps, sweep test); watch dynamic bands with very short attack (`EqDsp.cpp:607`) | [6], [7] |
| Recomputing coefficients per sample with trig | CPU | OK: per 16 samples and only while moving (`EqDsp.cpp:593-603`) | [4] |
| Interpolating coefficients outside the stable region | Instability | OK: linear interpolation between two stable biquads stays inside the stability triangle, and type changes are faded, not ramped (`EqDsp.cpp:564-576`) | [6] |
| Zipper noise from unsmoothed gain | Audible steps | OK: 20 ms smoothing in log-frequency, dB and log-Q (`EqDsp.cpp:415-417`, `:586-608`) | [4] |
| Denormals in recursive filters on silence | CPU spikes | OK: `ScopedNoDenormals` (`EqProcessor.cpp:445`) | JUCE |
| Linear phase not reporting latency, or the dry path not delayed | Phasey bypass, misaligned tracks | OK: `latencyOf`, dry ring delayed by the latency (`EqDsp.cpp:187-194`, `:793-814`) | §4.4 |
| Linear-phase FIR from a magnitude sampled only at L points (time aliasing) | Ripple | OK in effect: sampling 8x denser changed the error by under 0.3 dB in my check (scratch script; same Blackman window) | [14] |
| Linear phase too short for low-frequency bands, and the graph showing the ideal curve | The display lies at low frequencies | **MISTAKE (display)**: the graph draws each band's ideal magnitude in Linear mode (`EqGraph.cpp:494-498`), but the 2048-tap FIR misses a 60 Hz Q2 +6 dB bell by 3.0 dB and an 80 Hz 12 dB/oct high pass by 6 dB at 20 Hz; at 8192 (default) 0.6 dB on that bell and 5 dB on a 40 Hz Q4 -12 dB cut (scratch model of `LinearPhase.cpp:242-262`) | [12], [14] |
| Pre-ringing ignored | Linear-phase smear on transients | Fine: documented choice; Pro-Q has the same trade [13] | [13] |
| Linear-phase FIR swap without crossfade | Clicks on automation | OK: one-partition crossfade (`LinearPhase.cpp:470-489`) | [15] |
| Design on the audio thread | Dropouts | OK: worker thread; offline renders design inline for repeatability (`EqDsp.cpp:786-787`) | §4.1 |
| Lock on the audio thread | Priority inversion | OK in real time: `designLock` is taken only by the worker and by the offline audio thread (`EqDsp.cpp:484`, `:492`, `:786-787`) | §4.1 |
| Dynamic EQ detector hearing the post-EQ signal (feedback loop) | Pumping, instability | OK: feed-forward on the input (`EqDsp.cpp:816-866`) | [10] |
| Dynamic EQ result depending on block size | Offline and real-time renders differ | OK: gain computer on a free-running 8-sample clock (`EqDsp.cpp:359`, `:399`) | ours |
| Detector too wide (2nd-order band pass), so far tones move the band | Wrong triggering | OK: 4th order (`EqDsp.cpp:295-301`) | [11] |
| Analyzer not calibrated (sine reads wrong level) | Disagrees with meters | OK: window-sum scaling, -12 dBFS reads -12.09 dB (`Analyzer.cpp:59`; `docs/measurements/eq.txt`) | [19] |
| Analyzer averaged in dB | Noise reads about 2.5 dB low against a power average; levels jitter more | **Minor**: smoothing is in dB (`Analyzer.cpp:113-117`). A design choice, but a power average is the textbook one | [19], [32] |
| Analyzer taking the maximum bin per pixel | At high frequencies a pixel spans many bins, so noise reads several dB high and looks brighter than pink | **Minor**: `highestBetween` (`Analyzer.cpp:143-157`). Fine for peaks; without an octave-smoothing option the top octave of noise reads high | [19] |
| Analyzer on the audio thread | CPU in the audio callback | OK: UI thread; audio only pushes into a lock-free FIFO, and only while the editor is open | ours |
| Oversampling filters not reporting latency | Misalignment | OK: integer latency reported (`EqDsp.cpp:79`, `:91`) | JUCE |
| Character's waveshaper aliasing | Fold-back | OK: ADAA (`EqDsp.cpp:979-990`) | [21] |
| M/S conversion gain error | Level changes on M/S bands | OK: M = (L+R)/2, back as L = M+S (`EqDsp.cpp:729-748`) | ours |

## 6. Proposed Phase 6 items

**P6-EQ-1. Skip the per-step logs of settled bands.** Kind: performance. Priority: high. Effort: S. **Bit-exact.** No approval needed. Cache each band's last `frequencyHz`, `q` and their logs, and only call `std::log` when the input changes (`EqDsp.cpp:586-587`). Expected: about a third of a static EQ's CPU at 8 bands (estimate; to be measured). Test: the existing render-identity tests plus `eq cpu` before and after, five runs each.

*As built* (1 December 2026, every project): each band keeps the Freq and Q it last took the log of, and the logs; `std::log` runs again only when the value asked for changes. Test: `tests/EqP6Tests.cpp` renders against a frozen v1.7.4 engine (`tests/LegacyEqV174Dsp.*`), audio identical to the bit, settings still and moved half-way. CPU (`eq p6 cpu`, run 46554131758, Windows, median of five, 48 kHz, 128 samples, v1.7.4 against today in the same run, EQ-1, 2, 3 and 11 together): 8 bells 0.445 % to 0.257 % (−42 %), 24 bells 0.945 % to 0.646 % (−32 %), 24 Brickwall cuts 5.002 % to 3.541 % (−29 %), 8 dynamic bells 1.146 % to 1.082 % (−6 %). On the Mac runner (Apple silicon) the same rows were −2 %, +7 %, −1 % and −6 %: clang already vectorised the old loops there, and the figures move by that much between runs.

**P6-EQ-2. Run settled blocks in one pass.** Kind: performance. Priority: high. Effort: M. **Bit-exact** if each section processes its samples in the same order with the same coefficients. When no band is moving, mixing or due a redesign, filter the whole block per section, and only fall back to 16-sample chunks while something moves. Keep the 16-sample step clock counting so a later move starts on the same sample as today (otherwise the ramp timing, and so the output, would shift). Expected: 20-40 % less on static EQs. Test: render-identity on the existing fixtures, including automation that starts mid-block; CPU ratio to Comp.

*As built* (1 December 2026, every project): when no band moves, fades or is asked to, and no dynamic change differs from the one applied, a block is filtered in one pass per section (up to 512 samples, a 128-sample block at 4x), not in 16-sample chunks; the step clock keeps counting, so a move that starts later starts on the same sample as before. Test: as P6-EQ-1, with automation starting mid-block.

**P6-EQ-3. SSE2 for Stereo bands (both channels in one register).** Kind: performance. Priority: high. Effort: M. **Bit-exact** with SSE2 double, no FMA, the same operation order (check the build flags: `/fp:precise`, no `/arch:AVX2` contraction). Expected: about 1.7x on the band path; 24 Brickwall cuts from 5.03 % towards 3 %. Test: bit-identity against the scalar path on all band types and Brickwall; `eq w2` CPU.

*As built* (1 December 2026, every project): a Stereo band's two channels share one register (SSE2 on x86, NEON on Apple silicon), the same operations in the same order; the suite builds without FMA contraction, so the bits are the same. Test: as P6-EQ-1, all band types and Brickwall.

**P6-EQ-4. Show the realised linear-phase response.** Kind: correctness (display). Priority: high. Effort: S. **Bit-exact** (graph only). Needs layout approval only if a warning label is added. In Linear mode, draw the curve from the windowed FIR the worker designed (FFT of the final impulse), not the ideal bands, so a 2048 FIR's missing low end is visible. Test: a 60 Hz Q2 +6 dB bell at 2048 taps draws about +3 dB at 60 Hz (model value), matching a rendered sine sweep.

*As built* (1 December 2026, display only): `eq::LinearPhase` works out, per path (L, R, Mid, Side), how far the windowed FIR falls short of the ideal curve at 128 log-spaced points, on the worker after each design; in Linear mode the graph adds that shortfall to the total curve, so a short FIR's missing low end shows. No label (decision 4). Model `docs/research/phase6/eq-model.py`: a 60 Hz Q2 +6 dB bell realises about +3 dB at 60 Hz at 2048 taps, about +5.4 dB at 8192. Test: `eq::LinearPhase`'s correction at 60 Hz against the model (−2.98 dB at 2048, −0.58 dB at 8192), and none for a flat EQ.

**P6-EQ-5. Linear phase on the suite's own FFT.** Kind: performance. Priority: medium. Effort: M. **Changes output** on Windows (rounding), so projects saved before it keep `juce::dsp::FFT` via `stateVersion`; the Mac keeps vDSP and is unchanged. Use `fancy::dsp::RealFft` for the partition FFTs (`LinearPhase.cpp:39-40`). Expected: 2-4x on the convolver's FFT share (estimate from the spectral stage's experience, `ComplexFft.h:121-127`). Test: old-state renders bit-identical through the old path; new path within -120 dB of the old; CPU at each length.

*Step 4*, with CORE-3.

**P6-EQ-6. Longer linear-phase lengths, and a lighter window.** Kind: quality / feature. Priority: medium. Effort: S. **Changes output** for the window part (old path kept); adding a length is a **parameter change** (appended choice, needs approval). Add 32768 and 65536 at 48 kHz (latency 18432 and 36864 samples), to reach Pro-Q's "Very High" range [13]. Optionally replace Blackman with Hann or Kaiser β 6 for new instances: in my model, Hann cut the worst low-frequency error by 15-30 % at the same length (80 Hz 12 dB/oct high pass at 2048: 6.0 to 4.3 dB; at 8192: 0.57 to 0.35 dB), at the cost of higher sidelobe ripple far from the bands. Test: per-length error against the analog response for the five model cases; CPU at 65536 (more partitions or a non-uniform scheme may be needed, see P6-EQ-10).

*Deferred to step 6* (parameter); the window part goes with it.

**P6-EQ-7. Natural Phase mode.** Kind: feature. Priority: low. Effort: L. **Parameter** (an appended Phase choice) and approval needed. A mode whose phase follows the analog prototype rather than the matched minimum phase, which matters only near Nyquist where the matched filters' phase departs from analog. One known route is a short linear-phase FIR correction of the phase error above about 10 kHz on top of the IIR path (inferred; FabFilter doesn't document its method). Test: phase error against the analog prototype below 20 kHz at 44.1 kHz, and latency.

*Deferred to step 6* (parameter).

**P6-EQ-8. Decide on the topology with a modulation test.** Kind: correctness (verification first). Priority: medium. Effort: S for the test, M for a change. The test is **bit-exact** (no code change). Render a dynamic bell at Range -24 dB, attack 0.01 ms, on a 100 Hz sine plus noise, and measure the spectrum of the error against a smoothly modulated reference. If it shows clicks above -80 dB, move moving bands to a TPT/SVF form of the matched poles (**changes output**, old path kept), or smooth the dynamic change over at least the 16-sample ramp. Test: the same render after the change.

*As built* (1 December 2026, no change to the filters): `eq p6 dynamic modulation` (run 46554131758) put the output's energy above 1 kHz at −35.9 dB of the whole at attack 0.01 ms, against the input's own −35.6 dB; its input switches level abruptly, so it can't see down to −80 dB. The model `docs/research/phase6/eq8-model.py` isolates the filter form instead: the same 100 Hz Q1 bell as our transposed direct form II (coefficients every 16 samples, ramped per sample) and as a TPT state-variable bell, the same gain trajectory (0 to −24 dB, attack 0.01 to 10 ms, release 60 ms), an input with 2 ms edges (−63.7 dB above 1 kHz). Above 1 kHz, ours gives −38.9, −40.9, −46.0 and −49.1 dB at attack 0.01, 0.1, 1 and 10 ms; the state-variable form −28.2, −32.3, −43.0 and −47.8 dB. Ours is the cleaner of the two at every attack: the energy comes from the gain moving fast, not from the form. **Decision: the topology stays.** No output change, so no revision.

**P6-EQ-9. Analyzer: power averaging and fractional-octave smoothing.** Kind: quality. Priority: low. Effort: S. **Bit-exact** for audio (UI only). Adding an option needs **parameter/layout approval**; switching the existing smoothing to a power average without a new option needs only a decision. Average power, not dB, and add 1/3 to 1/12-octave smoothing like SPAN [19]. Test: white and pink noise read flat within 1 dB with tilt 3 and 4.5 dB/oct respectively, across 100 Hz-16 kHz.

*Step 5* (approved without an option, decision 4; it changes what the analyzer shows).

**P6-EQ-10. Non-uniform partitions for long linear-phase FIRs.** Kind: performance. Priority: low (only needed with P6-EQ-6). Effort: M. **Changes output** (rounding). Keep the first partitions at L/16 and use larger ones for the tail (Gardner; Wefers) [15], [16]; the suite already has a non-uniform convolver in Verb (`docs/research/2026-11-market-report-detailed.md:180`). Test: identical latency, CPU at 65536 under 1 %.

*With P6-EQ-6*, step 6.

**P6-EQ-11. Small bit-exact clean-ups.** Kind: performance. Priority: low. Effort: S. **Bit-exact.** Replace per-sample `%` in the delay rings (`EqDsp.cpp:807-810`, `:842-844`), skip zero-filling static bands' change arrays (`:269`), and hoist the detector's channel switch (`:334-340`). Test: render-identity.

*As built* (1 December 2026, every project): no `%` in the dry and detector rings; static bands don't fill their change arrays; the detector's channel switch hoisted. Test: as P6-EQ-1.

Not proposed: the matched filter design (already best practice and tested); Match's fit (equal to Pro-Q's approach); the spectral stage's design (lower latency than Pro-Q's); parallel bands like Nova (a different product).

## 7. Sources

1. M. Vicanek, "Matched Second Order Digital Filters", 2016: https://vicanek.de/articles/BiquadFits.pdf
2. R. Bristow-Johnson, Audio EQ Cookbook (W3C note): https://www.w3.org/TR/audio-eq-cookbook/
3. S. Orfanidis, "Digital Parametric Equalizer Design with Prescribed Nyquist-Frequency Gain", JAES 1997: https://www.ece.rutgers.edu/~orfanidi/ece346/pareq.pdf
4. A. Simper (Cytomic), "Linear Trapezoidal Integrated SVF": https://cytomic.com/files/dsp/SvfLinearTrapOptimised2.pdf
5. KVR, "Biquad (Nigel/RBJ) vs SVF (Cytomic/Zavalishin): differences": https://www.kvraudio.com/forum/viewtopic.php?t=600410
6. KVR, "Linearly interpolating filter coefficients at audio rate": https://www.kvraudio.com/forum/viewtopic.php?t=557579&start=15
7. KVR, "Biquad process differences" (DF-I vs TDF-II under modulation): https://www.kvraudio.com/forum/viewtopic.php?t=492285
8. KVR, "Stabilizing a modulating biquad filter": https://www.kvraudio.com/forum/viewtopic.php?t=461189
9. JUCE `dsp::Oversampling` documentation: https://docs.juce.com/master/classjuce_1_1dsp_1_1Oversampling.html
10. D. Giannoulis, M. Massberg, J. Reiss, "Digital Dynamic Range Compressor Design — A Tutorial and Analysis", JAES 2012: https://www.eecs.qmul.ac.uk/~josh/documents/2012/GiannoulisMassbergReiss-dynamicrangecompression-JAES2012.pdf
11. `docs/phase2_1-D.md` (our dynamic EQ design note)
12. FabFilter, Pro-Q 4 product page: https://www.fabfilter.com/products/pro-q-4-equalizer-plug-in
13. FabFilter, Pro-Q 4 processing modes: https://www.fabfilter.com/help/pro-q/using/processingmode, and manual https://www.fabfilter.com/downloads/pdf/help/ffproq4-manual.pdf
14. J. O. Smith, Spectral Audio Signal Processing, "Window method" and FIR design by frequency sampling: https://ccrma.stanford.edu/~jos/sasp/
15. W. G. Gardner, "Efficient Convolution without Input-Output Delay", JAES 43(3), 1995: https://www.aes.org/e-lib/browse.cfm?elib=7987
16. F. Wefers, "Partitioned Convolution Algorithms for Real-Time Auralization", RWTH Aachen, 2015: https://publications.rwth-aachen.de/record/466561
17. JUCE forum, "Juce FFT vs FFTW benchmarking?": https://forum.juce.com/t/juce-fft-vs-fftw-benchmarking/18787
18. marton78/pffft benchmarks: https://github.com/marton78/pffft
19. Voxengo SPAN user guide: https://www.voxengo.com/product/span/
20. iZotope Ozone EQ Match (product documentation): https://www.izotope.com/en/products/ozone.html
21. J. Parker, V. Zavalishin, E. Le Bivic, "Reducing the Aliasing of Nonlinear Waveshaping Using Continuous-Time Convolution", DAFx 2016: https://dafx16.vutbr.cz/dafxpapers/20-DAFx-16_paper_41-PN.pdf
22. Production Expert, favourite FabFilter plugin poll: https://www.production-expert.com/production-expert-1/favourite-fabfilter-audio-plugin-poll-the-results
23. Musehub, best EQ plugins 2026: https://www-cf.musehub.com/learn/best-eq-plugins
24. Samplefocus, best EQ plugins 2026: https://samplefocus.com/blog/best-eq-plugins-of-2026
25. Production Expert, why professionals use stock plugins: https://pro-tools-expert.squarespace.com/production-expert-1/why-professionals-use-stock-plugins
26. FabFilter forum, Pro-Q 4 spectral latency: https://prod.fabfilter.com/forum/topic/7945/q4-spectral-mode-delay
27. Apple, Linear Phase EQ overview in Logic Pro: https://support.apple.com/en-al/guide/logicpro/lgcef1edd389/mac
28. `docs/research/2026-11-market-report-detailed.md`, section 5
29. Tokyo Dawn, Nova manual: https://docs.tokyodawn.net/nova-manual/
30. Ableton, Live audio effect reference, EQ Eight: https://www.ableton.com/en/manual/live-audio-effect-reference/
31. Apple, Logic Pro Effects user guide: https://help.apple.com/pdf/logicpromac-effects/en_US/logic-pro-mac-effects-user-guide.pdf
32. G. Heinzel, A. Rüdiger, R. Schilling, "Spectrum and spectral density estimation by the DFT", 2002: https://holometer.fnal.gov/GH_FFT.pdf
