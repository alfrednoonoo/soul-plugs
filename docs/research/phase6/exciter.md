# Soul Exciter: Phase 6 DSP review

Code read: `plugins/exciter/src/ExciterDsp.cpp` and `.h`, `ExciterProcessor.cpp`, and from `fancy-core`: `SwitchedOversampler.cpp` (JUCE half-band FIR equiripple stages, integer latency), `Svf.h`, `Smoother.h`, `OutputCeiling.h`. Design note: `docs/exciter.md` (DSP, Wave 1 and Wave 2 with the pre-build check that dropped minimum-phase oversampling). CPU and aliasing: `docs/measurements/exciter.txt` (48 kHz, 128 samples: Off 0.088 %, 2x 0.770 %, **4x (default) 1.369 %**, 8x 2.270 %; worst alias at 4x −114.4 dBFS). Earlier research: market report §3; `docs/enhancements.md` §2 (items 1-7 built, 8 dropped by the user on 24 November 2026).

## 1. What ours does

Chunks of `maxChunk` samples (`ExciterDsp.cpp:229-237`).

| # | Block | Where | Cost / latency |
|---|---|---|---|
| 1 | Oversampling switch: fade out, swap, reset, fade in (`SwitchedOversampler::beginChunk`) | `ExciterDsp.cpp:280-281` | only while switching |
| 2 | Freq (and Freq 2) smoothed in log Hz over 30 ms, SVF coefficients (`exp`, `tan`) per sample while moving, stored per sample for the post filter | `:318-338`, `:197-206` | 0 when settled |
| 3 | Per channel, **both channels always** (a mono bus processes zeros as the right channel): sanitise, dry delay write, pre high-pass (SVF, 12 dB/oct) at Freq, × Clip Boost into the wet buffer; Band 2: high-pass at Freq 2 minus the top high-pass | `:340-360` | 1-2 SVF ticks per channel per sample |
| 4 | Punch (Wave 2): linked level, 5 ms smoothing, fast and slow followers, `20·log10` of their ratio, weight 0.5-2 | `:208-222`, `:362` | 1 `log10` per sample when on |
| 5 | Character → bias per base sample, held over its oversampled samples | `:240-247` | |
| 6 | **Oversampling up** (JUCE `Oversampling`, half-band FIR equiripple, −100/−90/−80 dB stages, linear phase), **the shaper** (cubic soft clip `x − 4x³/27`, ±1 beyond ±1.5, with first-order ADAA and a 1e-6 fallback, minus `shape(bias)`), **oversampling down**; Band 2 has its own oversampler and shaper | `:367-393`, `:249-276`, `:32-49` | the oversampler is **94 % of Exciter's cost at 4x** (1.369 % against 0.088 % at Off); latency 55/69/74 samples at 2x/4x/8x |
| 7 | Post high-pass at Freq (removes low intermodulation and the bias's DC), 0.45 fs Butterworth low-pass, × Harmonics × Mix Back (× Punch weight) | `:417-433` | 2 SVF/biquad ticks per channel per sample |
| 8 | High cut on the added part (Wave 2), faded, only when on | `:436-448` | 0 when Off |
| 9 | Width on the added part (Wave 2), only when not 100 % and stereo | `:451-457` | |
| 10 | Mix: delayed dry + added, × Output; Listen (added only); bypass; switch fade | `:459-469` | `%` twice per sample (`:341`, `:412`) |
| 11 | After the engine: output ceiling and Auto gain (Wave 1); the THD read-out and Auto gain run a private copy off the audio thread | `ExciterProcessor.cpp`; `docs/exciter.md` Wave 1 "As built" | |

`ScopedNoDenormals` in `processAudio` (`core.md` grep). With Harmonics at 0 % the wet path is multiplied by exactly 0, so the output is the delayed input bit for bit (`docs/exciter.md` "DSP").

## 2. Usual and best methods

| Block | Ours | Usual method | Best known method | Verdict | Source |
|---|---|---|---|---|---|
| Exciter topology | parallel: high-pass → drive → shaper → high-pass, added to the dry | Aphex-style: high-passed side chain, harmonic generator, mixed back | the same | best | [1], [2] |
| Shaper | cubic soft clip, even harmonics by bias, ADAA order 1 | tanh or polynomial; often no ADAA | ADAA plus moderate oversampling (ADAA lets 2x-4x do what 8x-16x would) | best | [3], [4] |
| Oversampling | FIR equiripple half-bands, linear phase, 4x default | JUCE IIR or FIR | linear phase is required here: a parallel path summed with the dry (the minimum-phase model gave a 9.6 dB notch at 16-20 kHz, `docs/exciter.md` §9) | best in kind; its cost is the issue (§3 a, b) | `docs/exciter.md` |
| Oversampling the whole wet path | the shaper's input includes the clean high-passed signal, all of it oversampled | same | same: the linear part needs the same delay as the harmonics, and only a linear-phase path gives that | fine | |
| Wet path while Harmonics is 0 | fully computed, then × 0 | same | skip while settled at 0, start from rest when it rises (as Band 2 already does, `:286-291`) | **should change** (P6-EXCITER-1) | |
| DC from the even-harmonic bias | `f(bias)` subtracted, post high-pass | DC blocker | same | best | |
| ADAA delay at Off | half a sample on the wet path, uncompensated | often ignored | compensate by delaying the dry half a sample (fractional) or by using the midpoint form | fine (minor, §5) | [4] |
| Mono | stereo processing with a silent right channel | | process the bus's channels | **should change** (P6-EXCITER-2) | |

## 3. Performance

| # | Hot spot | Where | Estimated gain | Output |
|---|---|---|---|---|
| a | **The whole wet path runs at Harmonics 0 % (the default)**: both pre filters, the 4x up/down FIR half-bands for two channels, the shaper and the post filters, all × 0 | `:340-433`, `:395-399` | at defaults almost all of 1.37 %. Skip while Harmonics is settled at 0 (and Harmonics 2, which is already skipped) | bit-exact while 0 (the output is the delayed input either way); changes output after Harmonics rises from 0 in mid-render (the wet path starts from rest, under the 20 ms fade-in of Harmonics' smoother), so old projects keep today's path through the DSP revision |
| b | The half-band FIR stages run scalar, per channel (JUCE `Oversampling`, inferred from its source) | `SwitchedOversampler.cpp` | a symmetric half-band FIR is a dot product per output sample: SSE2 does 2 doubles or 4 floats per instruction, 2-4x on 94 % of the cost | bit-exact only if the summation order is kept (lanes across channels, not across taps); otherwise changes output |
| c | Mono bus: the right channel's filters, oversampler and shaper process zeros | `:344-360`, `:417-433` | half the cost on mono tracks | bit-exact (channel 1 isn't written back for a mono bus, `:459`, and Width doesn't run in mono, `:312`) |
| d | `shape(bias)` recomputed for every oversampled sample, though bias changes once per base sample and is constant while Character is settled | `:273` | one cubic per oversampled sample | bit-exact (compute per base sample) |
| e | `%` with a run-time divisor twice per sample | `:341`, `:412` | 2 `idiv` per sample | bit-exact |
| f | `chunkFilters` and `chunkFilters2`: a whole `SvfCoefficients` copied per sample even when settled | `:324`, `:337` | small | bit-exact (use the settled coefficients directly) |
| g | Punch's `log10` of the follower ratio per sample | `:218` | compare the ratio with `10^(2/20)` and `10^(12/20)` to skip the clamp ends (0 or 1) without the `log10` | bit-exact at the clamped ends; between them unchanged |

Already good: Band 2, Punch, High cut and Width cost nothing while off (`:286-312`); the THD read-out and Auto gain run off the audio thread; all oversamplers are built in `prepare`.

## 4. The leaders

Who is most used: 2026 exciter and harmonic-enhancer roundups name iZotope Ozone Exciter, the Aphex Aural Exciter (Waves and UAD), Waves Vitamin, Process.Audio Sugar and FabFilter Saturn 2 among paid [5], [6], [7]; Logic's stock Exciter is the DAW one; free ones named are Slate Fresh Air (a limited giveaway), Airwindows Exciter, Viator DSP Stimulate and newer free releases [8].

### Paid

| Plugin | Why most used | What sets it apart | How (documented / inferred) | Ours |
|---|---|---|---|---|
| iZotope Ozone Exciter | in every list [5], [6] | multiband (up to 4), per-band modes (Warm, Tape, Tube, Retro...), oversampling, per-band mix | documented by iZotope (not fetched) | **worse**: two bands, one curve family (by design: Soul Sature has the modes) |
| Aphex Aural Exciter (Waves, UAD) | the original, in every list [6] | later Aphex units: Tune (the side chain's high-pass) and Harmonics (drive); Waves models the original valve Model 402, which lacks them [1] | documented [1], [2]; circuit modelling (inferred) | equal on topology; Punch (Wave 2) covers the transient emphasis |
| Waves Vitamin | in most lists [6] | five bands, each with harmonics amount and stereo width | documented by Waves (not fetched) | equal on width (Wave 2 item 43); fewer bands |
| Process.Audio Sugar | in the lists [7] | four-band parallel enhancer with a single "sugar" amount | documented by the vendor (not fetched) | equal in kind |
| FabFilter Saturn 2 | in most lists | multiband saturation with many styles and modulation | documented by FabFilter (not fetched) | Soul Sature's ground, not Exciter's |

### Free

| Plugin | Why most used | What sets it apart | How | Ours |
|---|---|---|---|---|
| Logic Exciter (stock) | Logic's | Frequency, Harmonics, Color 1 / Color 2 (odd/even) | documented by Apple (not fetched) | equal (Character) |
| Slate Fresh Air | a widely downloaded giveaway [8] | two knobs, Mid Air and High Air, dynamic HF processing | documented by Slate (not fetched) | different: ours generates harmonics; a dynamic HF boost is Soul EQ's |
| Airwindows Exciter | open source [8] | one-knob lift to grit | documented [8] | better on control and aliasing |

## 5. Common mistakes

| Mistake | Why it matters | Ours | Source |
|---|---|---|---|
| Shaper at the base rate with no anti-aliasing | aliasing (the very top an exciter adds to) | OK: ADAA + 4x by default, −114.4 dBFS worst | [3], `exciter.txt` |
| Off left without a warning | −20.5 dBFS aliases on hot material | partly: the manual's note (market report §3 "Gaps") | `exciter.txt` |
| DC from asymmetric shaping | headroom loss, thumps | OK: `f(bias)` subtracted, post high-pass | `docs/exciter.md` |
| Harmonics generated from the lows | mud | OK: pre high-pass at Freq, post high-pass removes low IMD | [1] |
| Wet and dry misaligned in a parallel path | combing at the top | OK: linear-phase oversampling with integer latency, dry delayed to match; minor at Off: ADAA's 0.5-sample delay on the wet path isn't compensated (about 75° at 20 kHz at 48 kHz) | [4], `docs/exciter.md` "DSP" |
| Minimum-phase oversampling in a parallel exciter | combs | OK: rejected after the model (`docs/exciter.md` §9) | |
| Unsmoothed Freq: zipper and filter jumps | clicks | OK: 30 ms log-Hz smoothing, coefficients per sample while moving | |
| Output overs at high Clip Boost | clipping downstream | OK: ceiling and Auto gain (Wave 1) | |
| Non-finite input | stuck filters | OK: sanitised (`:347`) | |
| Work done for an effect that is off | CPU | **MISTAKE** (perf) at Harmonics 0 % (`:340-433`) and on mono buses | §3 a, c |

## 6. Proposed Phase 6 items

**P6-EXCITER-1. Don't run the wet path while Harmonics is 0 %.** Kind: performance. Priority: high. Effort: S. **Bit-exact** while Harmonics is 0; changes output only when Harmonics rises from 0 during a render (the path starts from rest under Harmonics' 20 ms ramp, as Band 2 does); old projects keep today's always-on path through the DSP revision (P6-CORE-1). No approval. Expected: Exciter at its defaults from 1.37 % to about 0.05 % (the dry delay and smoothers). Test: legacy render at Harmonics 0 identical; a render raising Harmonics from 0 has no click (max sample step under the input's); CPU at defaults.

*As built* (1 December 2026, Exciter's **revision 1**, `ExciterDsp::latestDspRevision`): while Harmonics is settled at 0 and Band 2 is off, the top band rests: no pre filter, oversampler, shaper or post filters, and Punch's followers wait (its amount still glides). When Harmonics moves, the top band starts from rest (filters, ADAA state, its oversampler and Punch reset) under Harmonics' 20 ms fade-in. While it rests, the output is the delayed input, as at revision 0. Test: `tests/ExciterP6Tests.cpp`: at revision 1, Harmonics held at 0 (with High cut, Width and Listen moving) or never at 0, or Band 2 on, renders as v1.7.4 to the bit; a 3 kHz tone with Harmonics stepped from 0 to 100 % has no step in the top band's part larger than its settled part's, and matches v1.7.4's within -80 dB of the tone 0.3 s later. CPU (`exciter p6 cpu`, run 46568724860 (Windows) and 46564865704 (the Mac runner), median of five, 48 kHz, 128 samples, 4x), at the defaults (Harmonics 0): Windows 1.643 % to 0.080 % (−95 %) at revision 1, +0 % at revision 0, the Mac runner 1.369 % to 0.053 % (−96 %), −11 % at revision 0.

*A/B step 1* (5 December 2026: FancyBench `revisions`, build of run 46702352700, on the user's eight clips; figures are the difference's worst 400 ms window against the signal, where step 1 of section 5's rule needs −60 dB or lower): Harmonics jumping 0 to 60 % every 2 s: **inaudible** on six clips, **may be heard** on the bass and the chop (worst window −50.0 dB at most; all −50.0 to −88.1). 0 to 100 % every 0.5 s: inaudible on the drum loop, the vocal and the chords, may be heard on five (−39.3 to −67.0 dB). Level unchanged; latency 69 samples on both. Steps 2 and 3 (`difference.wav`, then ABX) are the user's.

*A/B steps 2 and 3* (6 December 2026, the user, Lacinato ABX, `old.wav` against `new-matched.wav`, 16 trials, 12 or more right = heard): the chop: 10/16 (p = 0.23), **not heard**, so the improvement ships.

**P6-EXCITER-2. Mono buses processed once.** Kind: performance. Priority: high. Effort: S. **Bit-exact.** §3 c. Expected: half the cost on mono tracks at every Oversampling setting. Test: mono-bus render identical; CPU on a mono bus.

*As built* (1 December 2026, every revision): on a mono bus the right channel isn't run (its input was zeros and its output never written): the pre filters, the wet buffers, the shaper and the post filters run one channel, and the oversamplers get a one-channel block (JUCE's later stages still pass two, so the saving is a little under half). A bus that turns stereo without the host preparing again starts its right channel from rest; hosts prepare on a layout change. Test: as P6-EXCITER-4, mono included. CPU at Harmonics 50 % on a mono bus: Windows 1.713 % to 1.531 % (−11 %), Mac 1.648 % to 1.134 % (−31 %).

**P6-EXCITER-3. SIMD half-band FIR for the oversampler (both channels per instruction).** Kind: performance. Priority: medium. Effort: M. **Bit-exact** if each lane is one channel and the tap order is unchanged; otherwise changes output (old path kept). No dependency if written in `fancy-core` (the same stages as JUCE's design, coefficients from JUCE's designer). Shared with Kicker and Sature (`SwitchedOversampler`) and with the linear-phase choices of Comp and Limit. Expected: up to 2x on the oversampler, the bulk of Exciter's cost at 2x-8x. Test: null against JUCE's output; `exciter.txt`'s aliasing figures unchanged; CPU rows.

*Not in step 3*: with CORE-11 (step 4 or 5); the oversampler is shared with Kicker and Sature.

**P6-EXCITER-4. Small bit-exact savings.** Kind: performance. Priority: low. Effort: S. **Bit-exact.** `shape(bias)` per base sample, no `%`, no coefficient copies while settled, Punch's clamped ends without `log10` (§3 d-g). Test: legacy renders.

*As built* (1 December 2026, every revision): `shape (bias)` once per input sample; the delay's write and read positions wrap with one comparison, not `%`; settled filters are used in place, not copied per sample; Punch's measure is 0 below a ratio of 10^(2/20) and 1 above 10^(12/20) (each with a 1e-9 margin) without the `log10`, as the clamp gives there. Test: `tests/ExciterP6Tests.cpp` against a frozen v1.7.4 copy (`tests/LegacyExciterV174Dsp.*`): five settings sets (Harmonics moving, at 0, to 0 and back with Band 2 and Punch, High cut and Width, everything), 44.1 and 96 kHz, mono and stereo, random blocks, every oversampling setting, a NaN: identical. CPU at Harmonics 50 %, stereo: Windows +1 % (within run-to-run spread), Mac −4 %.

**P6-EXCITER-5. Compensate ADAA's half sample at Off.** Kind: quality. Priority: low. Effort: S. **Changes output** at Oversampling Off with Harmonics up; old path kept. Delay the dry by half a sample with a first-order all-pass or use the midpoint ADAA form so the wet path has no extra delay [4]. Expected: the parallel sum at Off flat within 0.1 dB to 18 kHz (to be modelled; today's dip has not been measured). Test: sweep through Off at Harmonics 100 %, Mix Back −6 dB, Clip Boost 0 (nearly linear): sum within 0.1 dB of the 4x sum.

*Step 5* (it changes the sound at Off).

**P6-EXCITER-6. More bands (3-4), as Ozone Exciter and Vitamin.** Kind: feature. Priority: low. Effort: M. **Needs parameters and the drawer layout** (approval); defaults off keep old output. Each band is a copy of Band 2's path (own oversampler), so CPU grows by one oversampler per band; only after P6-EXCITER-3. Test: as Wave 2's test 2 for each band.

*Deferred to step 6* (parameters and layout).

## 7. Sources

1. MusicRadar, Waves Aphex Vintage Aural Exciter review (Tune and Harmonics on later units, the high-pass side chain): https://www.musicradar.com/reviews/tech/waves-aphex-vintage-aural-exciter-457388
2. Waves, mixing with the Aphex Vintage Aural Exciter (parallel use, how it adds harmonics): https://www.waves.com/mixing-with-aphex-vintage-aural-exciter-tips
3. J. Parker, V. Zavalishin, E. Le Bivic, "Reducing the aliasing of nonlinear waveshaping using continuous-time convolution", DAFx 2016: https://www.dafx.de/paper-archive/2016/dafxpapers/20-DAFx-16_paper_41-PN.pdf
4. S. Bilbao, F. Esqueda, J. Parker, V. Välimäki, "Antiderivative antialiasing for memoryless nonlinearities", IEEE SPL 24(7), 2017: https://ieeexplore.ieee.org/document/7914273
5. Puremix, best harmonic enhancer 2026: https://www.puremix.com/blog/best-harmonic-enhancer-plugin-in-2026
6. Nail The Mix, best exciter: https://www.nailthemix.com/best-exciter-plugin
7. Integraudio, best exciter plugins: https://integraudio.com/best-exciter-plugins/
8. Rysup Audio, best free exciter plugins 2026 (a vendor's list: used only for names): https://rysupaudio.com/blogs/news/best-free-exciter-plugin-2026
