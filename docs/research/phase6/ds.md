# Soul DS: Phase 6 DSP review

Code read: `fancy-core/src/DeEsser.cpp` and `fancy-core/include/fancy/dsp/DeEsser.h` (the engine, shared with Soul DS-Mini; DS calls it `DsDsp`, `plugins/ds/src/DsDsp.h`), `plugins/ds/src/DsProcessor.cpp`, and from `fancy-core`: `LinearCrossover.cpp`, `Svf.h`, `Compression.h`, `Smoother.h`, `OutputCeiling.h`. Design note: `docs/ds.md` (with its "As built" sections and the Hiss model). CPU: `docs/measurements/ds.txt` (run 42891911825: defaults 0.526 % = 1.51x Comp; Linear phase 1.684 % = 4.82x). Earlier research: `docs/enhancements.md` §11 (all six DS items built: Learn, dual band, slope, Reduce M/S, ceiling, Hiss). Soul DS-Mini runs the same engine: its review (`ds-mini.md`) refers here for every engine item.

## 1. What ours does

Chunks of 256 samples (`DeEsser.cpp:262-270`). Two passes per chunk: detection and gains, then the split and the mix.

| # | Block | Where | Cost / latency |
|---|---|---|---|
| 1 | Switches that change latency or structure (Lookahead, Linear phase, Shelf or Dual while linear, Reduce): fade out, swap, clear lines, fade in after refill | `DeEsser.cpp:280-329` | only while switching |
| 2 | Ballistics set per chunk (attack/release coefficients: `exp`) for DS and for Hiss | `:334-339` | 4 `exp` per chunk |
| 3 | Frequency and Width smoothers, stepped 16 at a time; filter design (`exp2`, `tan`, `pow`, `sqrt`) every 16 samples, also when settled | `:369-394`, `:205-219` | ~5 transcendental per 16 samples, always |
| 4 | Per-sample copies of the split's coefficients into chunk arrays (so pass 2 sees the coefficients of its own sample) | `:396-401` | 7 stores per sample |
| 5 | Detector source by Detector (L+R, Mid, Side, L, R, sidechain) | `:403-420` | **no non-finite check** on main or sidechain |
| 6 | Per detector (two with L+R or sidechain L+R): SVF band-pass (or high-pass for Shelf), 1-3 more stages for 24/48 dB/oct; `20·log10` of the magnitude; Hiss envelope (15 ms); peak held 1 ms then falling 20 dB/s; full-band 50 ms mean square and `10·log10` (Relative) | `:424-466` | 2 `log10` per detector per sample: **4 per sample at defaults** |
| 7 | Link: max of the two levels | `:468-469` | |
| 8 | Per channel: 8:1 soft-knee gain computer (or Hiss's 1 dB per dB), limited by Range, follower in dB, `pow(10, −dB/20)` | `:471-479` | **2 `pow` per sample, also when the reduction is exactly 0** |
| 9 | Low band (Dual band, Phase 4 W2): the same detector, follower and gain on its own filters; runs until fully released after Dual goes off | `:482-550` | 0 when off |
| 10 | Meters: `pow` of the shown level, computed **twice** with the same argument (`:553-554`); history: `−20·log10` of each channel's gain, though the reduction in dB is already known (`smoothed`, `:476`); column length division and atomic load every sample (`:559`) | `:552-565` | 2 `pow` + 2 `log10` per sample, display only |
| 11 | Lookahead line (always written, read at 0 when Off), `%` per channel | `:568-577` | 3 `%` per sample |
| 12 | Reduce Mid or Side: to M/S, the cut channel takes the deeper gain, the other exactly 1 | `:583-601` | only when chosen |
| 13 | Split, per channel: Linear phase (`LinearCrossover`: 3 bands, or 2 with Shelf, 5 or 4 with Dual; uniformly partitioned, 8 × 512) with the raw signal and the gain delayed by its latency; or Shelf (SVF high-pass); or **Band: a bell whose Q widens with the cut, its coefficients (a `sqrt`, a division) built every sample per channel** | `:604-662` | Band: 1 `sqrt` + 1 division + 1 SVF tick per channel per sample; Linear: 2559 samples latency at 48 kHz |
| 14 | Cut: `reference + (gain − 1)·band`, or `reference·gain` (Wide); Low band's cut after it; Listen = reference − processed | `:665-692` | exact passthrough at gain 1 |
| 15 | Output, switch fade, bypass against the delayed dry; `%` per sample on the dry line | `:704-723` | |
| 16 | After the engine: the output ceiling (`OutputCeiling`), out of the path while Off | `DsProcessor.cpp:279-280` | its latency when on |

Latency: Lookahead (0, 1, 2 or 5 ms) + 2559 samples with Linear phase (`:112-115`). `ScopedNoDenormals` at `DsProcessor.cpp:255`. Defaults measured 0.526 %; the transcendental count at defaults is about 4 `log10` + 2 `pow` (audio) + 2 `pow` + 2 `log10` (display) + 2 `sqrt` per sample.

## 2. Usual and best methods

| Block | Ours | Usual method | Best known method | Verdict | Source |
|---|---|---|---|---|---|
| Sibilance detector | band-pass (12/24/48 dB/oct) peak, 1 ms hold, 20 dB/s fall; Relative to the 50 ms full-band RMS | band-pass or high-pass sidechain compressor; relative mode in Pro-DS ("Single vocal") and Waves Sibilance | the same; Pro-DS's Single vocal mode is documented as "highly intelligent" detection (inferred: a classifier of sibilant frames); Sibilance uses waveform analysis rather than a filter (vendor) | fine; the slow 20 dB/s fall is a documented choice that holds the cut through a sibilant (`docs/ds.md:55`, `:363`) | [1], [2], [3] |
| Split-band cut | a bell whose Q widens as it cuts (Width = half-depth points), minimum phase; or linear-phase bands | dynamic EQ band, or crossover split and a gain on the high band | dynamic bell (Pro-Q, Pro-DS split) or linear-phase split (Pro-DS) | best | [1], [4] |
| Linear-phase split | `LinearCrossover`: **all** bands convolved, only one (two with Dual) used | FIR bank | convolve only the band(s) cut | **should change** (P6-DS-1, bit-exact) | §3 a |
| Gain computer | 8:1 soft knee, Range limit | ratio compressor | same | best | [5] |
| Gain to linear | `pow` per channel, also at 0 dB | same | skip at 0 dB (exactly 1); one `pow` when linked | **should change** (P6-DS-2) | |
| Bell coefficients | rebuilt every sample per channel | per block, or per sample while moving | per sample only while the gain or the filter moves | **should change** (P6-DS-3) | |
| Oversampling | none | none (most de-essers) | Pro-DS offers up to 4x linear-phase oversampling | fine; low item (P6-DS-9) | [1] |
| Input guard | none | sanitise non-finite input | sanitise, as Comp, Gate, TS do | **should change** (P6-DS-4) | `comp.md` §5 |

## 3. Performance

| # | Hot spot | Where | Estimated gain | Output |
|---|---|---|---|---|
| a | **Linear phase convolves every band.** `LinearCrossover::processPartition` runs `convolve` for each of `activeBands` (`LinearCrossover.cpp:266-284`), each with its own spectrum, but the engine reads only band 1 (or bands 1 and 3 with Dual, `DeEsser.cpp:638-643`). Each band's output depends only on its own kernel, so not computing the others leaves the used ones bit for bit the same | `LinearCrossover.cpp:266-284`; `DeEsser.cpp:605`, `:638-643` | 3 bands → 1: two thirds of the inverse FFTs and complex MACs; 5 → 2 with Dual. Linear phase from 1.684 % to an estimated 0.8 % | bit-exact (a mask of wanted bands in `LinearCrossover`) |
| b | `pow` for each channel's gain also when the reduction is exactly 0 (most of the time: only sibilants are cut), and twice when linked | `DeEsser.cpp:477` | `pow(10, −0/20)` is exactly 1: skip; when linked both followers see the same target and coefficients, so their states are equal: one `pow` | bit-exact (for the link case, reuse the first `pow` when the two followers' values are equal, compared at run time) |
| c | The meter's `fromDb` computed twice with the same argument, every sample | `:553-554` | 1 `pow` per sample | bit-exact |
| d | History: `−20·log10(gain)` per channel per sample, though `smoothed` (the dB it came from) is at hand; and the meter level could be kept as a max in dB and converted once per block | `:553-557` | 2 `log10` + 1 `pow` per sample, display only | display values change by rounding only (no audio change) |
| e | Bell coefficients (`sqrt`, a division, three products) per channel per sample, even when the gain is 1 and the filter settled | `:655-661` | 2 `sqrt` + 2 divisions per sample; rebuild only when `gain`, `warped` or `Q` differs from the last sample's | bit-exact (same inputs, same expression) |
| f | The filter design every 16 samples even when Frequency and Width are settled | `:369-394` | about 5 transcendental per 16 samples | bit-exact (skip while both smoothers are settled and the design is current) |
| g | Detector `log10` per detector per sample (peak path) and the full-band `log10` (Relative): needed for the peak's dB fall and the relative level | `:436`, `:459` | could run the hold and fall in the linear domain (a fall of 20 dB/s is a constant factor per sample), but that changes rounding | changes output: low priority |
| h | `%` on the lookahead line (`:574`, `:577`), the raw and gain lines (`:625`, `:629`, `:636`, `:700-701`), the dry line (`:712`, `:714`) | as listed | 5-9 `idiv` per sample | bit-exact (compare-and-wrap) |
| i | Mono bus: the right channel copies the left (`:404`), and the second channel's split, bell and gain run | `:404`, `:613-693` | with Detector L+R and a mono bus, both detectors and both channels compute the same values | bit-exact if skipped |
| j | Column length: division and atomic load every sample | `:559` | hoist per chunk | bit-exact |

Already good: the Low band costs nothing while off; Linear phase designs on a worker; switches are faded; the Hiss envelope is cheap.

## 4. The leaders

Who is most used: 2026 de-esser roundups put FabFilter Pro-DS first, with Waves Sibilance, iZotope Nectar / RX De-ess, oeksound soothe2, Waves Renaissance DeEsser and Sonnox SuprEsser after it; Techivation T-De-Esser is the usual free pick [6], [7], [8].

### Paid

| Plugin | Why most used | What sets it apart | How (documented / inferred) | Ours |
|---|---|---|---|---|
| FabFilter Pro-DS | first in the roundups [6], [7] | Single vocal ("intelligent") and Allround modes; Wide or Split band; linear-phase split; lookahead to 15 ms; stereo link with Mid or Side only; up to 4x oversampling | documented [1], [4]. Inferred: Single vocal detects sibilant frames by their spectral shape, not just level in a band | equal on Wide/Split, Linear phase, Link with M/S (Reduce, Phase 4), Relative; **worse**: lookahead to 5 ms (Pro-DS 15), no oversampling (P6-DS-9); Single vocal's detection: missing (P6-DS-8) |
| Waves Sibilance | highly rated for transparency [7] | detects sibilance by waveform analysis, no band setting needed (vendor wording) | documented in outline by Waves (not fetched) [2] | different approach; ours needs a frequency, which Learn sets |
| iZotope Nectar / RX De-ess | in most lists [6] | spectral (per-bin) de-essing, which only touches the frequencies that are sibilant at that moment | documented by iZotope (not fetched) | **missing**: a spectral mode (P6-DS-10, large) |
| oeksound soothe2 | in most lists [6] | dynamic resonance suppression over the whole spectrum | documented by oeksound (not fetched) | covered by Soul FIR's Resonance mode, not DS |
| Waves Renaissance DeEsser | the budget classic [6] | split or wide, one band, fast | documented by Waves (not fetched) | better |

### Free

| Plugin | Why most used | What sets it apart | How | Ours |
|---|---|---|---|---|
| Techivation T-De-Esser | the usual free pick [6], [8] | one Intensity knob, "Sharpness", auto threshold behaviour | documented by Techivation (not fetched) | better on control; equal on automatic level (Relative + Learn) |
| Logic DeEsser 2 (stock) | Logic's | Relative / absolute detection, split or wide, filter view | documented by Apple (not fetched) | equal |
| Cubase DeEsser (stock) | Cubase's | Auto threshold, band with solo | documented by Steinberg (not fetched) | equal |

## 5. Common mistakes

| Mistake | Why it matters | Ours | Source |
|---|---|---|---|
| Fixed absolute threshold, so quiet "s" sounds are missed and loud vowels trigger | uneven results | OK: Relative threshold by default; bursts at −30, −18, −6 dBFS all cut by 6.64 dB (`ds.txt`) | [1], [3] |
| Wide-band cut by default (dulls the whole vocal) | lisping, dull vowels | OK: Split (bell) by default; vowels −0.21 dB (`ds.txt`) | [3] |
| Static band-pass for the cut: a deep cut takes out too wide or too narrow a band | holes or residual "s" | OK: the bell widens as it deepens so Width marks the half-depth points (`:653-657`) | `docs/ds.md` |
| Too-slow detector release, so the cut spills over the next vowel | lisping | fine by design: 20 dB/s fall holds through a sibilant (`docs/ds.md:55`, `:363`); the follower's Release then sets the recovery; vowels measured −0.21 dB | |
| Zero-latency detector that misses the first ms of the "s" | the sibilant's start passes | OK: Lookahead 1/2/5 ms (`ds.txt`: −6.42 dB in the first ms at 2 ms) | [1] |
| Split filter's coefficients read at the wrong sample when blocks change | sound depends on the host's block size | OK: per-sample coefficient arrays (`:354-357`, `:396-401`) | |
| Non-finite input poisoning the filter states | permanent silence or noise | **MISTAKE**: no check on main or sidechain input (`DeEsser.cpp:403-406`; `DsProcessor.cpp:253-276` passes the host buffer straight in) | `comp.md` §5 |
| Linear phase computing bands it never uses | CPU | **MISTAKE** (perf) `LinearCrossover.cpp:266-284` with `DeEsser.cpp:638-643` | §3 a |
| Detector and audio misaligned in Linear phase | the cut lands early | OK: the gain waits the crossover's latency (`:627-629`) | |
| Denormals in the detector filters | CPU spikes | OK: FTZ (`DsProcessor.cpp:255`) | |
| Listen that solos the band rather than what's removed | misleading | OK: Listen plays reference − processed (`:692`) | |
| Threshold and Range not smoothed (§4 rule 2) | a host's automation arrives as steps once per block; while a sibilant is being cut, each step moves the reduction within the 0.5 ms Attack, a staircase on the band (zipper) | **MISTAKE**: read per chunk and used directly (`DeEsser.cpp:474-475`, from `DsProcessor.cpp:151`, `:156`); DS-Mini's Amount and Auto Amount feed the same two values | `CLAUDE.md` §4 |

## 6. Proposed Phase 6 items

**P6-DS-1. Linear phase: convolve only the bands the cut uses.** Kind: performance. Priority: high. Effort: S. **Bit-exact.** No approval. Add a band mask to `LinearCrossover::process` (MultiComp passes all bands); DS passes band 1, or 1 and 3 with Dual. Expected: Linear phase from 4.82x Comp to about 2.3x. Test: the linear-phase legacy render (test 1's v1.6.0 comparison, with Linear phase, Shelf and Dual) identical; CPU row "linear phase".

*As built* (1 December 2026, every revision): `LinearCrossover::setWantedBands`, a mask of the bands convolved and written; DS asks for band 1, or 1 and 3 with two bands. MultiComp keeps every band. Each band depends only on its own kernel, so the used ones are the same to the bit. CPU (`ds p6 cpu`, run 46538575964, Windows, median of five, 48 kHz, 128 samples, the test voice, the frozen v1.7.4 engine against a new instance in the same run, all of DS-1 to 6 together): defaults 0.743 % to 0.546 % (−26 %), a mono bus 0.737 % to 0.442 % (−40 %), Linear phase 2.222 % to 1.219 % (−45 %), Linear phase with two bands 3.441 % to 1.873 % (−46 %).

**P6-DS-2. Gains: skip `pow` at 0 dB, one `pow` when linked.** Kind: performance. Priority: high. Effort: S. **Bit-exact.** §3 b. Expected: 2 `pow` per sample most of the time. Test: every DS and DS-Mini legacy render identical; CPU at defaults.

*As built* (1 December 2026, every revision): no `pow` when a follower's reduction is exactly 0 (the gain is exactly 1, as `pow` gives); the right channel takes the left's gain when its reduction is the same (linked, or one detector). The Low band the same. Test: `tests/DsP6Tests.cpp` compares audio, meters and every history column with a frozen v1.7.4 copy (`tests/LegacyDeEsserV174.*`): thirteen settings sets (Band, Shelf, Hiss, Wide, Linear phase, Dual, the detectors, Reduce Mid and Side, Listen, Lookahead), stereo and mono, two, one or no sidechain channels, still and moved half-way, and a mono bus that turns stereo half-way.

**P6-DS-3. Bell coefficients only when they change; filter design only while moving.** Kind: performance. Priority: high. Effort: S. **Bit-exact.** §3 e, f. Test: legacy renders; a Frequency sweep render identical to today's.

*As built* (1 December 2026, every revision): each channel's bell keeps its last gain, frequency and Q and builds its coefficients again only when one differs (the same expression); the detector and split design is made again only when Freq, Width or the shape has moved, and the Low band's likewise. Test: as P6-DS-2, settings moved half-way included.

**P6-DS-4. Sanitise non-finite input.** Kind: correctness. Priority: high. Effort: S. **Bit-exact** for finite input (the only case today's projects render meaningfully). Replace NaN and ±inf by 0 on the main and sidechain reads (`:403-406`), as Comp does. Test: a block with a NaN then normal audio: output finite and recovering within the latency; DS-Mini the same.

*As built* (1 December 2026, every revision): main, sidechain and the dry path read a NaN or an infinity as 0, and so does DS-Mini's Auto Amount. Test: NaN and ±infinity on main and sidechain render exactly as zeros there, at both revisions, in four settings sets; DS-Mini through the processor with Auto Amount on.

**P6-DS-5. Meters and history without per-sample conversions.** Kind: performance. Priority: medium. Effort: S. Audio bit-exact; the display's reduction values change by rounding. §3 c, d, j. Test: audio renders identical; history values within 1e-6 dB of today's.

*As built* (1 December 2026, every revision): the meters report the chunk's loudest level, converted once; the history's reduction is the column's smallest gain, converted once; the column length once a chunk. The conversions never fall as their value rises, so the displayed values are the same to the bit (not just within rounding, as the item allowed). Test: as P6-DS-2, the meter readings compared too.

**P6-DS-6. No `%` per sample; mono computed once.** Kind: performance. Priority: medium. Effort: S. **Bit-exact.** §3 h, i. Test: legacy and mono-bus renders.

*As built* (1 December 2026, every revision): no `%` on any line. On a mono bus with Detector L+R, or with a mono or missing sidechain, one detector runs while both have heard the same since the last reset, and the right takes the left's state when they part. On a mono bus (Reduce Both) the right audio channel isn't heard: while its gains have been the left's since the engine was prepared, it doesn't run (split, bell, lines, the crossover's right channel), and it catches up from the left when they part. The audio channels' sync restarts only in `prepare`, since `reset` keeps the linear crossover's state. Test: as P6-DS-2, mono and the mono-to-stereo render included.

**P6-DS-11. Smooth Threshold and Range (and so DS-Mini's Amount).** Kind: correctness. Priority: medium. Effort: S. **Changes output** only while they move (automation, Learn, DS-Mini's Amount and Auto Amount); a settled value is bit-exact, because a one-pole `Smoother` lands exactly on its target. Old projects keep the unsmoothed path through the DSP revision (P6-CORE-1) if the legacy automation test needs it. 20 ms, as the suite's other parameters. Test: Threshold automated −40 to −10 dB in 128-sample steps over a sibilant burst: no step in the gain larger than the smoothed curve's (max sample-to-sample change of the band's gain under 0.05 dB); the automation bit-identity test still passes.

*As built* (1 December 2026, DS's and DS-Mini's **revision 1**, `DeEsser::latestDspRevision`): Threshold and Range, and the Low band's, glide over 20 ms (`fancy::dsp::Smoother`), so automation, Learn, DS-Mini's Amount and Auto Amount don't step the cut; settled, each is its target to the bit. Revision 0 takes each value at once. Model (`docs/research/phase6/ds-model.py`): Wide, a steady 6 kHz sine at −12 dBFS on the sidechain, Threshold automated −10 to −40 dB in 1024-sample blocks: the gain's largest step per sample 0.0229 dB at revision 0, 0.0008 dB at revision 1, both settling at −24.42 dB. Test: that case through `DeEsser`, step over 0.015 dB at revision 0, under 0.003 dB at revision 1, the settled gains within 1e-4 dB; every settings set at revision 1 with still settings renders as v1.7.4.

*A/B step 1* (5 December 2026: FancyBench `revisions`, build of run 46702352700, on the user's eight clips; figures are the difference's worst 400 ms window against the signal, where step 1 of section 5's rule needs −60 dB or lower): Threshold gliding −40 to −10 dB over 4 s: **inaudible** on the bass, the drum loop and the vocal, **may be heard** on five (worst window −54.4 dB at most; all eight −54.4 to −70.7). Extreme (over 0.5 s, with Range gliding −3 to −15 dB over 0.7 s): may be heard on all eight, −33.6 to −55.0 dB. Levels within 0.002 dB. DS-Mini's figures are in its note. Steps 2 and 3 (`difference.wav`, then ABX) are the user's.

*A/B steps 2 and 3* (6 December 2026, the user, Lacinato ABX, `old.wav` against `new-matched.wav`, 16 trials, 12 or more right = heard): the lead: 8/16 (p = 0.60), **not heard**, so the improvement ships.

**P6-DS-7. Lookahead to 10 or 15 ms.** Kind: feature. Priority: low. Effort: S. **Needs a parameter change** (appended Lookahead choices; approval). Pro-DS goes to 15 ms [1]. Default keeps old output. Test: the "first 1 ms" test at the new choices.

*Deferred to step 6* (parameter).

**P6-DS-8. A sibilance classifier for the Relative detector (Pro-DS "Single vocal").** Kind: feature / quality. Priority: low. Effort: L. **Needs approval** (a detection choice). Inferred from Pro-DS's description [4]: weight the band level by how sibilant the frame's spectrum is (spectral centroid or high-to-low band ratio over 2-5 ms). No ML dependency. Model in Python on the test vocals first. Test: on the dense-vowel test material, vowels reduced at most 0.1 dB while bursts keep ≥ 6 dB.

**P6-DS-9. 2x oversampling in Wide mode.** Kind: quality. Priority: low. Effort: M. **Needs a parameter** (approval). Wide mode multiplies the whole signal by a gain that moves in 0.5 ms; Pro-DS offers up to 4x [4]. Measure the aliasing first (a 15 kHz tone with a 6 kHz sibilant burst at 12 dB cut); propose only if it is above −90 dBFS.

**P6-DS-10. A spectral de-essing mode.** Kind: feature. Priority: low. Effort: L. **Needs approval** (parameter, layout). Per-bin gains in the band, as iZotope's spectral de-essers do (documented by vendor, not fetched); `StftFrames` already exists. Latency would be a frame. Model first.

## 7. Sources

1. FabFilter Pro-DS online help (modes, linear-phase split, lookahead up to 15 ms, oversampling): https://www.fabfilter.com/help/pro-ds ; overview: https://fabfilter.com/help/pro-ds/using/overview
2. Waves Sibilance (product page): https://www.waves.com/plugins/sibilance
3. Sage Audio, top 10 de-essers (split vs wide, threshold behaviour): https://www.sageaudio.com/articles/top-10-de-essers
4. FabFilter Pro-DS product page ("highly intelligent Single Vocal and classic Allround modes"): https://fabfilter.com/products/pro-ds-de-esser-plug-in
5. D. Giannoulis, M. Massberg, J. D. Reiss, "Digital Dynamic Range Compressor Design: A Tutorial and Analysis", JAES 60(6), 2012: https://www.eecs.qmul.ac.uk/~josh/documents/2012/GiannoulisMassbergReiss-dynamicrangecompression-JAES2012.pdf
6. Produce Like A Pro, the best de-esser plugin (free and paid): https://producelikeapro.com/blog/best-de-esser-plugin/
7. Music Industry How To, 11 best de-esser plugins 2026: https://www.musicindustryhowto.com/de-esser-vst-plugins/
8. Rysup Audio, best free de-esser plugins 2026: https://rysupaudio.com/blogs/news/best-free-de-esser-plugins-2026
9. Production Expert, the best de-esser plugins for vocals and dialogue: https://www.production-expert.com/production-expert-1/the-best-de-esser-plugins-for-vocals-and-dialogue
