# Soul Chorus: Phase 6 DSP review

Code read: `plugins/chorus/src/ChorusDsp.cpp` and `.h`, `ChorusProcessor.cpp`, and from `fancy-core`: `Svf.h`, `Smoother.h`. Design note: `docs/chorus.md` (Engine, Parameters, "As built" with the CPU history). Model: `docs/research/chorus-model.py`, `chorus-prepush.py`. CPU: run 45052618864, 1.15x Comp at defaults and 1.48x at 6 voices (`docs/chorus.md` "As built"). Earlier research: `docs/research/new-plugins-features.md` §2 (the chorus survey and decisions).

## 1. What ours does

One loop, one sample at a time (`ChorusDsp.cpp:375-650`). Zero latency.

| # | Block | Where | Cost / latency |
|---|---|---|---|
| 1 | Mode, LFO shape or Tempo sync change: the wet fades out, switches, fades in; Delay snaps while silent | `:379-394` | only while switching |
| 2 | Filter coefficients (Low cut, High cut, Age's low-pass) every 8 samples, only when their inputs moved | `:396-405` | |
| 3 | Input sanitise; Mono input sums L+R | `:407-414` | |
| 4 | Smoothers: Rate, Depth, Delay (50 ms), Feedback, Width, LFO phase, normalise; per voice gain, position, offset | `:417-425`, `:462-466` | about 7 + 3 × 6 `next()` per sample |
| 5 | Centre delay and sweep cached while Delay, Depth and Mode are still (Flange's log map: `log`, `pow`) | `:427-430`, `:89-90` | |
| 6 | LFOs (sine, triangle, smooth random; Ensemble's second LFO; Dimension's opposite pair) computed every 8 samples per voice and channel, followed linearly between | `:439-457`, `:506` | 12 LFO evaluations per 8 samples at 6 voices |
| 7 | Per active voice and channel: delay in ms → samples, **Hermite (4-point cubic) read** from the channel's line, at least 3 samples back | `:473-480` | 2 cubic reads per voice per sample |
| 8 | Narrowing and equal-power pan per voice (`cos`, `sin` only when its place moves); sum with 1/√Voices | `:486-501`, `:540` | |
| 9 | Feedback: gain-weighted mean of the voices, 5 Hz DC block, ±4 guard, written with the input | `:511-522` | |
| 10 | Wet tone: Low cut (SVF high-pass) and High cut (SVF low-pass), blended in; Age: fast `tanh` (drive 1-4), a low-pass 18 to 5 kHz, LCG hiss | `:525-565` | Age on by default (25 %) |
| 11 | Keep bass mono: the wet's side high-passed at Low cut | `:567-576` | 1 SVF per sample, also when off (blended out) |
| 12 | Ducking: input peak, `20·log10` compare with −24 dBFS, attack/linear-dB release, `pow` | `:578-598` | 1 `log10` + 1 `pow` per sample while Ducking is above 0 |
| 13 | Wet/Dry/Listen/Output/bypass; a mono bus gets the mean of the two outputs | `:600-633` | |

`ScopedNoDenormals` in `processAudio` (`core.md` grep); the DC block's state snaps to 0 under 1e-20 (`:516`). **Tail: none reported** (`FancyProcessor.h:40`), though Feedback up to ±90 % rings.

## 2. Usual and best methods

| Block | Ours | Usual method | Best known method | Verdict | Source |
|---|---|---|---|---|---|
| Modulated delay read | 4-point Hermite | linear interpolation (dulls the top and modulates its loss with the LFO), or all-pass (wrong for fast modulation) | cubic (Hermite or Lagrange 3rd order), or windowed sinc for the cleanest | best for the cost | [1], [2] |
| LFO | computed every 8 samples, linear between, on the DSP's own clock | per sample or per block | control-rate with interpolation (ours) | best | [3] |
| Voice spread | shared phase clock with offsets; Ensemble's second LFO at 6.7× Rate, 7 % depth | Roland Juno: one or two triangle LFOs on two BBD lines; Dimension D: opposite LFOs | the same; ours generalises to 6 voices | best | [4], [5] |
| BBD colour ("Age") | `tanh`, a low-pass, hiss | BBD emulations model the clock, compander and anti-alias filters (Holters-Parker) | a BBD model with the clock tied to the delay (`delay.md` P6-DELAY-9 does this for Delay's BBD) | fine (a light flavour, not a model) | [6] |
| Feedback DC | 5 Hz one-pole DC block | DC block | same | best | |
| Ducking | peak → dB → compare | the same | compare in the linear domain while idle | fine (§3) | |
| Tail | not reported | the delay plus the feedback's decay | report it | **should change** (P6-CHORUS-1) | `core.md` P6-CORE-9 |

## 3. Performance

| # | Hot spot | Where | Estimated gain | Output |
|---|---|---|---|---|
| a | Ducking: `20·log10` of the peak every sample, only to compare with −24 dBFS; `pow` every sample while Ducking is above 0, even when `duckDb` is exactly 0 | `:586`, `:597` | compare the peak with `10^(−24/20)` (smallest double whose `log10` passes, as `gate.md` P6-GATE-7); skip `pow` at 0 | bit-exact |
| b | Keep bass mono's SVF runs when the option is off (blended out at 0) | `:568-576` | 1 SVF per sample when off | bit-exact while off (the state would start from rest when switched on, under the 20 ms blend: changes output only then) |
| c | Low cut and High cut SVFs run when Off (blended out) | `:546-550` | 2 SVF per channel per sample when Off | as (b) |
| d | Smoothers for 6 voices stepped every sample, also for the voices that are off (gain 0, `:468`) | `:464-466` | about 18 `next()` per sample | bit-exact (a settled flag) |
| e | Two Hermite reads per voice (L and R lines) even with Mono input, where both lines hold the same signal and, in Classic and Ensemble, the same delay for both channels when LFO phase is 0 | `:473-477` | half the reads in that case; a rare setting (LFO phase defaults to 90°) | bit-exact |
| f | History column: fine (`samplesPerColumn` hoisted, `:372`) | | | |

Already good: LFOs at control rate with exact segment continuity; cached pan laws, Age values, Flange map and filter coefficients; masks instead of `%` for the lines; voices with gain 0 skip their reads.

## 4. The leaders

Who is most used: chorus roundups for 2026 name Arturia Chorus JUN-6 and Dimension-D, Native Instruments Choral, Kilohearts Chorus, TAL-Chorus-LX, Eventide and Soundtoys modulation tools, and the DAW stock choruses (Logic Chorus and Ensemble, Ableton Chorus-Ensemble) [7], [8]; TAL-Chorus-LX and Kilohearts Chorus are the free standards.

### Paid

| Plugin | Why most used | What sets it apart | How (documented / inferred) | Ours |
|---|---|---|---|---|
| Arturia Chorus JUN-6 | in every list [7] | the Juno-60's two modes (I, II, I+II), BBD noise | documented [4]. Inferred: BBD modelling | equal on the sound family (Classic/Ensemble, Age); **worse** on BBD realism (light flavour) |
| Arturia Chorus DIMENSION-D | in most lists [7] | four fixed modes, opposite LFOs, very subtle | documented [5] | equal (Dimension mode) |
| Native Instruments Choral | in the lists [7] | chorus, ensemble, flanger and vibrato modes with up to 4 voices, Scatter | documented [9] | equal (5 modes, 6 voices) |
| Logic Ensemble (stock) | Logic's | up to 8 voices, two LFOs plus random, per-voice spread | documented by Apple (not fetched) | equal (6 voices, Ensemble's second LFO) |
| Valhalla SpaceModulator / Eventide modulation | named in roundups [8] | many flanger and chorus algorithms | documented by vendors (not fetched) | narrower range of algorithms |

### Free

| Plugin | Why most used | What sets it apart | How | Ours |
|---|---|---|---|---|
| TAL-Chorus-LX | the long-standing free Juno chorus [8] | Juno-60 modes I and II, Stereo width, very low CPU | documented by TAL (not fetched) | equal on the sound family; better on control |
| Kilohearts Chorus | free in Kilohearts Essentials [10] | simple: Delay, Rate, Depth, Spread, Voices | documented [10] | better |
| Ableton Chorus-Ensemble (stock) | Live's | Classic, Ensemble (three delay lines), Vibrato | documented by Ableton (not fetched) | equal |

## 5. Common mistakes

| Mistake | Why it matters | Ours | Source |
|---|---|---|---|
| Linear interpolation of the modulated read | high-frequency loss that moves with the LFO (a "modulated low-pass") | OK: Hermite (`:476`) | [1] |
| All-pass interpolation for a moving delay | transients and phase errors at fast rates | OK: not used | [2] |
| LFO steps per block | zipper, block-size-dependent sound | OK: control rate every 8 samples on the DSP's clock; offline equals real time at random blocks | `docs/chorus.md` |
| Delay jumping when Voices or Mode change | clicks | OK: offset glides; Mode fades (`:379-394`); largest step 1.7× the tone's | `docs/chorus.md` |
| Feedback with DC build-up | thumps, headroom | OK: 5 Hz DC block | |
| Delay reaching zero at full depth | flattening, artefacts | OK: sweep held under 95 % of the centre delay | `docs/chorus.md` |
| Denormals in the feedback path | CPU spikes | OK: FTZ plus the 1e-20 snap (`:516`) | |
| Saturating the wet at the base rate | aliasing | minor: Age's `tanh` at drive 1-4 on the wet, unoversampled; the Age low-pass after it doesn't remove what already folded | [11] |
| Tail not reported with feedback | offline renders cut the ring | **MISTAKE** `FancyProcessor.h:40` (no override in Chorus) | `core.md` |
| Mono collapse: a stereo chorus summed to mono combs | thin sound in mono | documented: the model's check 3; the mono bus gets the mean (`:632`) | `docs/chorus.md` |

## 6. Proposed Phase 6 items

**P6-CHORUS-1. Report the tail.** Kind: correctness. Priority: medium. Effort: S. **Bit-exact** for audio. No approval. Tail = the longest delay in use plus the feedback's decay to −60 dB: `delay × ln(1000) / −ln(|Feedback|)` (about 0.5 s at 90 % and 7 ms, 0.04 s at 0 %). Test: `getTailLengthSeconds` > 0 and follows Feedback; the host harness's offline render keeps the ring. (Part of `core.md` P6-CORE-9.)

*As built* (1 December 2026): `ChorusProcessor::getTailLengthSeconds` is the Delay knob plus the sweep's 5 ms, times one plus the repeats Feedback takes to fall 60 dB (ln 1000 / -ln |Feedback|): 12 ms at the defaults, 0.80 s at Delay 7 ms and Feedback 90 %. Audio unchanged. Test: `tests/ChorusP6Tests.cpp` reads it at Feedback 0 and -90 %.

**P6-CHORUS-2. Ducking without per-sample `log10`/`pow` while idle.** Kind: performance. Priority: low. Effort: S. **Bit-exact.** §3 a. Test: the Ducking legacy render identical.

*As built* (1 December 2026, every revision): Ducking's -24 dBFS test is `max (peak, 1e-9) >= ` the smallest peak whose level passes (`fancy::dsp::smallestLevelOverDb`, by bisection over the doubles), the same test to the bit; no `pow` at no duck. Test: `tests/ChorusP6Tests.cpp` against a frozen v1.7.4 copy (`tests/LegacyChorusV174Dsp.*`): four settings sets moving every 0.25 s (every mode, voices, Feedback, Ducking, the filters on and off, Age, a mono input), random blocks: identical. CPU (`chorus p6 cpu`, run 46568724860 (Windows) and 46564865704 (the Mac runner), Ducking 50 %, filters on): Windows −4 %, the Mac runner −4 %.

**P6-CHORUS-3. Skip the off filters and the off voices' smoothers.** Kind: performance. Priority: low. Effort: S. Bit-exact while off; switching a filter on then starts it from rest under its 20 ms blend (changes output only then; old path kept). §3 b, c, d. Expected: up to 5 SVF ticks and 15 `next()` per sample with Low cut, High cut or Keep bass mono off. Test: legacy renders; a filter switched on mid-render has no click.

*As built* (1 December 2026, Chorus's **revision 1**, `ChorusDsp::latestDspRevision`): Low cut, High cut and Keep bass mono rest while off and settled, and start again from rest under their 20 ms blend. Left out: the off voices' smoothers (a settled `next()` is one comparison since P6-CORE-2). Test: at revision 1, filters held on (the defaults) or off render as v1.7.4 to the bit; switched back on, no sample step beyond v1.7.4's own largest, and within -60 dB of it 0.3 s later. CPU with the three filters off: Windows 0.730 % to 0.618 % (−15 %), Mac 0.625 % to 0.450 % (−28 %).

*A/B step 1* (5 December 2026: FancyBench `revisions`, build of run 46702352700, on the user's eight clips; figures are the difference's worst 400 ms window against the signal, where step 1 of section 5's rule needs −60 dB or lower): Low cut jumping 20 to 150 Hz every 2 s and 20 to 400 Hz every 0.5 s: **inaudible** on all sixteen renders (−330 dB or lower). Keep bass mono switching On and Off every 2 s: inaudible on seven clips (−63.4 to −103 dB); the chop's worst window is −59.0 dB, 1 dB short. Level unchanged. Steps 2 and 3 (`difference.wav`, then ABX) are the user's.

*A/B steps 2 and 3* (5 December 2026, the user, Lacinato ABX, `old.wav` against `new-matched.wav`, 16 trials, 12 or more right = heard): Keep bass mono on the chop: 7/16 (p = 0.77), **not heard**, so the improvement ships.

**P6-CHORUS-4. A light BBD model for Age (clock-tied filtering).** Kind: quality. Priority: low. Effort: M. **Changes output** with Age above 0; old path kept. Tie Age's low-pass to the delay in use (a BBD's bandwidth falls as its clock slows for longer delays), as Holters and Parker describe [6], and as `delay.md` P6-DELAY-9 proposes for Delay. Model first; no parameter. Test: at Age 100 %, the wet's −3 dB point falls as Delay rises (7 ms against 20 ms), and Age 0 stays bit-identical.

*Step 5* (it changes Age's sound).

**P6-CHORUS-5. 2x oversampling or ADAA for Age's saturation.** Kind: quality. Priority: low. Effort: S. **Changes output** with Age on; old path kept. Measure first: at Age 100 % (drive 4) on a −6 dBFS 5 kHz tone, the aliasing in the wet; propose only if above −80 dBFS. First-order ADAA of the fast `tanh` (its antiderivative `log cosh`) costs about one more evaluation per sample [11].

*Step 5*, after its measurement.

## 7. Sources

1. J. O. Smith, "Delay-line interpolation" (linear, Lagrange, all-pass; their behaviour under modulation): https://ccrma.stanford.edu/~jos/pasp/Delay_Line_Interpolation.html
2. J. Dattorro, "Effect design, part 2: delay-line modulation and chorus", JAES 45(10), 1997: https://ccrma.stanford.edu/~dattorro/EffectDesignPart2.pdf
3. U. Zölzer (ed.), DAFX, 2nd ed., ch. 2 (modulated delays: vibrato, flanger, chorus), Wiley 2011: https://www.dafx.de/DAFX_Book_Page_2nd_edition/index.html
4. Arturia Chorus JUN-6: https://www.arturia.com/products/software-effects/chorus-jun-6/overview
5. Arturia Chorus DIMENSION-D: https://www.arturia.com/products/software-effects/chorus-dimension-d/overview
6. M. Holters, J. Parker, "A combined model for a bucket brigade device and its input and output filters", DAFx 2018: https://dafx.de/paper-archive/details/KbFTgvcTMmHQ2bHZvOUekw ; C. Raffel, J. Smith, "Practical modeling of bucket-brigade device circuits", DAFx 2010: https://dafx.de/paper-archive/details/JhVfAOFXD1lAtctkMTUODg
7. Modwheel, best chorus plugins (2026): https://modwheel.net/effects/best-chorus-plugins
8. Plugin Review Lab, best chorus plugins 2026: https://pluginreviewlab.com/best-chorus-plugins/
9. Native Instruments, CHORAL manual: https://native-instruments.com/ni-tech-manuals/mod-pack-manual/en/choral
10. Kilohearts Chorus: https://kilohearts.com/products/chorus
11. J. Parker, V. Zavalishin, E. Le Bivic, "Reducing the aliasing of nonlinear waveshaping using continuous-time convolution", DAFx 2016: https://www.dafx.de/paper-archive/2016/dafxpapers/20-DAFx-16_paper_41-PN.pdf
