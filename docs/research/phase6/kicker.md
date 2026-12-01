# Soul Kicker: Phase 6 DSP review

Code read: `plugins/kicker/src/KickerDsp.h` (Boost and Sub paths, mode crossfade, Sub length, make-room, polarity, soft clip), `SubGenerator.h` (the Divider), `KickerDucker.h` (Duck), `KickerProcessor.cpp` (the oversampled clip stage, ceiling, Auto gain), and from `fancy-core`: `Svf.h`, `Smoother.h`, `SwitchedOversampler.cpp`, `TempoTrigger`, `OutputCeiling.h`. Design notes: `docs/kicker.md` (Boost; Wave 1; Wave 2 clipper; Duck) and `docs/kicker-sub.md` (Sub mode). CPU: `docs/measurements/kicker.txt` (engine 0.117 %; processor at defaults 0.179 %; Duck + Soft clip + 4x 1.799 %, 10.06x the defaults), `kicker-sub.txt`. Earlier research: market report §2; `docs/enhancements.md` §1 (all seven items built). Python checks in a scratch folder (`kick.py`, the generator's envelope and output filters).

## 1. What ours does

Zero latency unless the clip is oversampled or the ceiling is on.

| # | Block | Where | Cost / latency |
|---|---|---|---|
| 1 | Smoothers per sample: Freq and Q (log, 30 ms; SVF coefficients per sample only while moving), Wet, Dry, Output, Mono, Soft clip, bypass; in Sub also Mode, Sub level, Mono sub, Cutoff and Sub low-pass (generator filters redesigned per sample while moving), polarity, make-room | `KickerDsp.h:175-188`, `:267-294` | about 9 `next()` per sample settled (14 in Sub) |
| 2 | Boost: mono blend, TPT SVF band-pass (constant peak gain) × k, 15 Hz Butterworth high-pass (biquad), `in·Dry + wet·Wet`, × Output | `:196-209` | 1 SVF + 1 biquad per channel per sample; no non-finite check on the input |
| 3 | Sub (Divider): per generator, 20 Hz SVF high-pass, 4th-order Butterworth low-pass at Cutoff (two SVFs), peak envelope (1 ms / 30 ms), zero crossings with 10 % hysteresis and interpolated timing, period trend, group-delay compensation (`atan2` ×3 at each crossing), phase correction spread over a period, gate (5 ms), `sin` per sample, 4th-order low-pass at Sub low-pass, 15 Hz high-pass | `SubGenerator.h:74-203` | about 5 SVF ticks, 1 biquad, 1 `sin` per generator per sample; one generator with Mono sub (default), two without |
| 4 | Sub length (Wave 1): onset detection on the generator's envelope; a 20 ms fade in 60 dB, `pow` per sample during the fade | `KickerDsp.h:231-258` | `pow` only during fades |
| 5 | In Sub mode **the Boost path still runs** (its filters feed the crossfade `boost + (withSub − boost)·mode`, `:326-341`) | `:323-341` | 1 SVF + 1 biquad per channel per sample with Mode settled at Sub |
| 6 | Make-room (Wave 1): SVF high-pass on the source, only while in use | `:335-338` | |
| 7 | Duck (Phase 4): key peak, `20·log10` per sample, wanted duck between −24 and −12 dBFS, follower in dB, `pow` per sample unless exactly 0; the plain path when Duck is 0 and let go | `KickerDucker.h:45-62` | 1 `log10` + 1 `pow` per sample while active |
| 8 | Soft clip: linear to 0.7, then a `tanh` knee; base rate, or (Wave 2) inside a `SwitchedOversampler` (linear phase, no Thiran allpass, exact padding) at 2x or 4x | `KickerDsp.h:155-164`, `:352-353`; `docs/kicker.md` Wave 2 "As built" | 1 `tanh` per (oversampled) sample above the knee; latency 55 (2x) / 68 (4x) |
| 9 | Bypass against the input (delayed by the oversampler when on), ceiling, Auto gain | `KickerProcessor.cpp` | |

`ScopedNoDenormals` in `processAudio` (`core.md` grep).

## 2. Usual and best methods

| Block | Ours | Usual method | Best known method | Verdict | Source |
|---|---|---|---|---|---|
| Boost band-pass | TPT SVF, constant peak gain, modulation-safe | biquad peak EQ | TPT SVF | best | [1] |
| Sub generation | zero-crossing divider with hysteresis, interpolated timing, period trend and delay compensation, sine oscillator | flip-flop octave divider (square wave, then filtered: the classic dbx 120 / LoAir style), or pitch-shift down | pitch tracking + sine (SubCulture's "adaptive engines", inferred); a divider with a sine and phase correction is the clean variant | fine; very cheap (0.12 % engine) | [2], [3], [4] |
| Sub amplitude | the detector's peak envelope (1 ms attack, 30 ms release) times the sine | envelope follower | an envelope with no ripple at the bass's own frequency: peak hold over a period, or the band's quadrature envelope | **should change** (P6-KICKER-1) | model below, [5] |
| Mode crossfade | both paths, `boost + (withSub − boost)·mode` | | the same while fading; only the chosen path when settled | **should change** (§3 a) | |
| Soft clip | `tanh` knee; oversampled by a linear-phase FIR (Wave 2) | `tanh` at base rate | ADAA at base rate, or oversampling (ours) | fine; ADAA at Off is a low item (P6-KICKER-5) | [6] |
| Duck | key peak → dB → follower → `pow` | the same (ducker / sidechain compressor) | the same; compare in the linear domain while idle | fine | |
| Input guard | none | sanitise non-finite input | as Comp, Gate, TS, Exciter | **should change** (P6-KICKER-2) | `comp.md` §5 |

**The sub's envelope ripples at twice the source frequency.** The sine is multiplied by the peak envelope of the band (`SubGenerator.h:84`, `:109`). On a sustained note the envelope falls over 30 ms between peaks and jumps back at each one, so the sub is amplitude-modulated at twice the source frequency. A model (`kick.py`: the generator's 4th-order low-pass at Cutoff 100 Hz, its envelope, the sine at half the frequency, the 4th-order Sub low-pass at 120 Hz), a steady −6 dBFS sine: ripple 1.16 / 0.94 / 0.79 / 0.59 dB and sub THD **−26.8 / −29.8 / −32.5 / −38.1 dB** at 40 / 50 / 60 / 80 Hz. On a short kick this is masked; on an 808 or a bass, where a sub generator is also used, it is 2-5 % distortion of a sub that should be a clean sine. Holding the envelope's peak for 25 ms before its release (the period of 40 Hz) gives −113 dB at all four, at the cost of a sub tail 25 ms longer before it starts to fall (Sub length still ends it). A quadrature envelope of the band would avoid the longer tail; it costs an all-pass pair.

## 3. Performance

| # | Hot spot | Where | Estimated gain | Output |
|---|---|---|---|---|
| a | Sub mode settled: the Boost path's SVF and high-pass still run per channel, and the result is crossfaded with a weight of exactly 1 | `KickerDsp.h:326`, `:341` | 1 SVF + 1 biquad per channel per sample; also `boost + (withSub − boost)·1` is not bit-equal to `withSub`, so skipping it changes rounding | changes output (rounding); old path kept. The Boost filters would then restart from rest when switching back, under the 20 ms crossfade |
| b | Smoothers stepped per sample when settled (about 14 in Sub) | `:175-188`, `:267-294` | a per-block "anything moving" flag | bit-exact |
| c | Duck: `log10` per sample on the key while active | `KickerDucker.h:52` | compare the peak with `10^(−24/20)` to skip when the wanted duck is 0 below −24 dBFS, and with `10^(−12/20)` for the full duck above −12 | bit-exact at those ends |
| d | Mono bus: one channel already (`numChannels`), fine | `:199`, `:323` | | |
| e | The generator's group-delay compensation: 3 `atan2` per confirmed crossing | `SubGenerator.h:192-203` | once per period: negligible | |
| f | Sub length's fade: `pow` per sample for 20 ms after each hit | `KickerDsp.h:257` | a multiplicative step per sample would do it with no `pow`, but rounds differently | changes output: not worth it |

The engine is already the cheapest in the suite (0.12 %); the oversampled clip (1.8 % with Duck at 4x) is the expensive part, and it is opt-in. Its oversampler is the shared one (`exciter.md` P6-EXCITER-3 would speed it up too).

## 4. The leaders

Who is most used: bass-enhancer and sub-generator roundups name Waves MaxxBass, Waves LoAir and Submarine, Baby Audio SubCulture (2026), ujam Subcraft and Logic's SubBass among the category; most are paid [7], [8], [9], [10]; the free side is mostly DAW stock (Logic SubBass, FL's Fruity Bass Boost). The market report (§2) covers the paid ones; Sub mode (Phase 3) and Phase 4 Wave 1/2 closed its gaps except the psychoacoustic one, which the user assigned to Soul Sature (`docs/enhancements.md` §1).

### Paid

| Plugin | Why most used | What sets it apart | How (documented / inferred) | Ours |
|---|---|---|---|---|
| Waves MaxxBass | the psychoacoustic standard [7], [8] | harmonics an octave above the bass, so small speakers imply it | documented [7], [8] | missing by decision (Soul Sature covers small-speaker bass) |
| Waves LoAir | the subharmonic classic [7] | new content an octave below, filtered | documented [7]. Inferred: a divider or pitch shift down | equal (Sub mode, −1 and −2 oct) |
| Waves Submarine | newer Waves sub generator [7] | pitch-tracked sub with drive, filters | documented [7] | equal on tracking; ours is cheaper and zero-latency |
| Baby Audio SubCulture | 2026 release, widely reviewed [9] | three adaptive pitch-tracking engines, best on monophonic sources | documented [9]. Inferred: pitch detection, not crossings | **worse** on sources with unstable crossings (no pitch detector); better on latency (0) |
| ujam Subcraft | reviewed [10] | sub with automatic sidechain ducking | documented [10] | equal (Duck, Phase 4) |

### Free and stock

| Plugin | Why most used | What sets it apart | How | Ours |
|---|---|---|---|---|
| Logic SubBass (stock) | Logic's | two bands, each generating a subharmonic with its own ratio; Wet/Dry | documented by Apple (not fetched) | equal on the idea; ours tracks better (interpolated crossings, trend) |
| FL Fruity Bass Boost / Ableton EQ low shelf (stock) | stock | a boost, not a generator | documented | equal to Boost mode |

## 5. Common mistakes

| Mistake | Why it matters | Ours | Source |
|---|---|---|---|
| Octave divider that chatters on wiggles near zero | sub drops out or doubles | OK: 10 % hysteresis, interpolated crossings (`SubGenerator.h:121-135`) | [2], `docs/kicker-sub.md` |
| Square-wave divider output | buzzy harmonics | OK: a sine, then a 4th-order low-pass | [2] |
| Sub that starts at a non-zero phase on each hit | clicks | OK: restarts at the next crossing; the re-trigger test passes | `docs/kicker-sub.md` |
| Sub lagging the kick by the detector's delay | the sub smears behind the transient | OK: group-delay compensation at each crossing (`:162-165`) | |
| Envelope ripple modulating the generated sine | sub THD −27 to −38 dB on steady notes | **MISTAKE** `SubGenerator.h:84`, `:109` | model §2 |
| DC or subsonic energy in the added path | woofer excursion, headroom | OK: 15 Hz high-pass on both paths | `docs/kicker.md` |
| Boost by a biquad modulated per block | zipper on Freq sweeps | OK: TPT SVF, per-sample coefficients while moving | [1] |
| Soft clip at the base rate | aliasing (−37 dB error below 20 kHz at Off) | OK: optional 2x/4x (−57.7 / −71.9 dB); Off stays the default for zero latency | `kicker.txt` |
| A Thiran allpass for integer latency in a clip path | phase shift of the click's top octaves | OK: fixed (exact padding instead, `docs/kicker.md` Wave 2) | |
| Non-finite input | the filters stay at NaN | **MISTAKE**: no check (`KickerDsp.h:196-201`, `:325`) | |
| Phase between wet and dry | thin sum near 20 Hz | documented: the 15 Hz high-pass's lead, +5.8 dB instead of +6 at 50 Hz (`docs/kicker.md` "Latency and phase") | |

## 6. Proposed Phase 6 items

**P6-KICKER-1. A ripple-free sub envelope.** Kind: quality. Priority: high. Effort: S. **Changes output** in Sub mode; old projects keep today's envelope through the DSP revision (P6-CORE-1). No parameter. Hold the envelope's peak for 25 ms before its 30 ms release (model: THD from −27...−38 dB to −113 dB at 40-80 Hz), or use the band's quadrature magnitude (no longer tail). Model both on the §6.4 kick and the sweeping kick before choosing. Test: a steady 50 Hz tone, sub THD under −80 dB; the existing Sub tests (energy at 40 Hz, the sweep within 5 %, no clicks) still pass.

*Step 5* (it changes the sub's sound).

**P6-KICKER-2. Sanitise non-finite input.** Kind: correctness. Priority: high. Effort: S. **Bit-exact** for finite input. Test: a NaN block then audio: finite output, recovering.

*As built* (1 December 2026, every revision): `KickerDsp::sanitise` turns a NaN or infinite main-input sample into 0 at the top of `processAudio`, before the meters, the dry copy for the oversampled clip and the engine; Duck's key reads a NaN or infinity as silence. Test: `tests/KickerP6Tests.cpp`: through the processor, in Boost and in Sub mode with Duck from the sidechain and the clip at 4x, a render with a NaN and two infinities is the render with zeros there, sample for sample, and finite; Duck's gains with bad key samples are those with zeros.

**P6-KICKER-3. Run only the chosen path once the mode crossfade has settled.** Kind: performance. Priority: low. Effort: S. **Changes output** by rounding in Sub mode; old path kept. §3 a. Expected: about a third of the Sub engine. Test: Sub render within 1e-7 of today's; mode switches still click-free.

*Not in step 3* (it changes rounding; step 5).

**P6-KICKER-4. Skip settled smoothers; Duck's ends without `log10`.** Kind: performance. Priority: low. Effort: S. **Bit-exact.** §3 b, c. Test: legacy renders (Boost against `LegacyKickerDsp.h`, Sub and Duck against `LegacyKickerW1Dsp.h`).

*As built* (1 December 2026, every revision), Duck's half: the key's peak below -24 dBFS and above -12 dBFS (each with a 1e-9 margin) gives the wanted duck without the `log10`, as the clamp gives there. The settled-smoother half is left out: since P6-CORE-2 a settled `next()` is one comparison. Test: Duck's gains against a frozen v1.7.4 copy (`tests/LegacyKickerDuckerV174.h`) on bursts from -60 to +6 dBFS, the edges exactly included, three depths and two releases: identical.

**P6-KICKER-5. ADAA on the soft clip at Oversampling Off.** Kind: quality. Priority: low. Effort: S. **Changes output** with Soft clip on and Clip oversampling Off; old path kept. First-order ADAA of the `tanh` knee (its antiderivative is `log cosh`, cheap to tabulate) adds half a sample of delay to the clipped samples only; model first, as Wave 2's clip test does (error below 20 kHz, today −37.2 dB at Off). Test: that figure improves by at least 10 dB at Off.

*Step 5* (it changes the sound).

**P6-KICKER-6. A pitch-detecting tracker for unstable sources (later).** Kind: feature / quality. Priority: low. Effort: L. **Needs a parameter** (an engine choice; approval). SubCulture's adaptive engines (inferred: pitch detection) track sources whose zero crossings are unreliable (distorted bass, layered kicks). A YIN-style detector over 2-3 periods would add latency or a prediction; `harmony.md` already has a pitch detector to reuse. Model first.

*Deferred to step 6* (parameter).

## 7. Sources

1. A. Simper (Cytomic), "Linear trapezoidal integrated SVF": https://cytomic.com/files/dsp/SvfLinearTrapOptimised2.pdf
2. Sound On Sound, Waves MaxxBass review (and how subharmonic generators work): https://www.soundonsound.com/node/4923542
3. Waves, bass plugins and sub enhancers compared (MaxxBass, LoAir, Submarine): https://waves.com/bass-plugins-and-sub-enhancers-compared
4. Dubspot, Baby Audio SubCulture: https://blog.dubspot.com/plugins/baby-audio-subculture
5. J. O. Smith, "Analytic signals and Hilbert transform filters": https://ccrma.stanford.edu/~jos/st/Analytic_Signals_Hilbert_Transform.html
6. J. Parker, V. Zavalishin, E. Le Bivic, "Reducing the aliasing of nonlinear waveshaping using continuous-time convolution", DAFx 2016: https://www.dafx.de/paper-archive/2016/dafxpapers/20-DAFx-16_paper_41-PN.pdf
7. Waves, bass plugins and sub enhancers compared: https://waves.com/bass-plugins-and-sub-enhancers-compared
8. Sound On Sound, MaxxBass: https://www.soundonsound.com/node/4923542
9. Dubspot, Baby Audio SubCulture: https://blog.dubspot.com/plugins/baby-audio-subculture
10. MusicRadar, the best bass enhancement plugins: https://www.musicradar.com/news/tech/10-of-the-best-vst-au-bass-enhancement-plugins-639124
