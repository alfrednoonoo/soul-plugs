# Soul MultiComp: Phase 6 DSP review

Code read: `plugins/multicomp/src/MultiCompDsp.cpp`, `MultiCompDsp.h`, `Crossover.h`, `MultiCompProcessor.cpp`, and from `fancy-core`: `dsp/MinPhaseCrossover.h`, `dsp/LinearCrossover.h` with `src/LinearCrossover.cpp`, `dsp/ShelfCascade.h`, `dsp/Compression.h`, `dsp/Upward.h`, `dsp/Smoother.h`, `dsp/Svf.h`. Design note: `docs/multicomp.md`. CPU: `docs/measurements/multicomp*.txt`, `docs/research/bench-2026-11-17.md`. Earlier research: `docs/research/2026-11-market-report-detailed.md` §8, `docs/enhancements.md` §7 (all seven items built). The gain computer, follower and output limiter are shared with Soul Comp: see `comp.md` and its items, which are not repeated here. Python checks were run in a scratch folder (not the repo); their results are quoted where used.

## 1. What ours does

No oversampling. The audio is cut into chunks of at most 128 samples (`MultiCompDsp.cpp:924-932`, `MultiCompDsp.h:131`).

| # | Block | Where | Cost / latency |
|---|---|---|---|
| 1 | Input sanitise (non-finite to 0), bypass delay write, copy into float work buffers. A mono bus is read twice, as L and R | `MultiCompDsp.cpp:943-957` | one `isfinite` and one `%` per sample (`:945`); mono costs as stereo |
| 2 | Main split, LR 24 / LR 48 (per crossover since Wave 2): a cascade of splits, each Linkwitz-Riley low/high pair built from TPT SVFs, with separate state for the low and the high chain; each lower band then goes through the all-pass (`x - 2k·band`) of each crossover above it | `MinPhaseCrossover.h:110-172` | LR 24, 4 bands: 15 SVF ticks per channel per sample (12 split + 3 all-pass); 8 bands: 49. LR 48 doubles. Latency 0 |
| 2b | Crossover moves: log-Hz smoother per crossover, coefficients (`exp` + `tan`) per sample only while moving | `MinPhaseCrossover.h:118-125`, `:186-204` | 0 when settled |
| 3 | Linear phase instead of 2: one Kaiser-windowed sinc low-pass per crossover (β 10.06, 4095 taps at 48 kHz), bands as differences, each band convolved separately by a uniformly partitioned overlap-save convolver (8 × 512, float, `juce::dsp::FFT`); design on a worker thread, crossfade over one partition | `LinearCrossover.cpp:140-201`, `:221-298`, `:300-333` | latency 2559 samples (53 ms) at 48 kHz (`LinearCrossover.h:40`); per 512 samples per channel: 1 forward FFT, N inverse FFTs, N × 8 × 513 complex MACs |
| 4 | Sidechain split: the same crossover without compensation, only while a band needs the key (`needsKey`) | `MultiCompDsp.cpp:59`, `:433-440`, `:968-969` | 12 ticks/ch at 4 bands LR 24, when used |
| 5 | Per band: 11 smoothers stepped every sample, RMS-size coefficient (`exp`) only while it moves | `MultiCompDsp.cpp:598-611` | 11 compare-and-branch per band per sample when settled |
| 6 | Per-band lookahead: the band audio waits the largest band's Look in a ring, each detector waits the difference in its own ring | `MultiCompDsp.cpp:617-664` | 4 `%` per band per sample when any lookahead is on (`:622, :623, :653, :660`) |
| 7 | Detector EQ (Wave 2): 2 + 2 SVF sections (24 dB/oct HP/LP) and a first-order tilt, skipped when off and settled | `MultiCompDsp.cpp:666-701`, `:493-551` | 0 at defaults |
| 8 | Level: one-pole mean square per channel, the louder of L/R, then one `10·log10` per band (already linked, not per channel). M/S/L/R bands read one channel | `MultiCompDsp.cpp:706-726`, `:26-29` | **1 `log10` per band per sample, always** |
| 9 | Gain computer (quadratic knee, `|slope|`, so ratio < 1 expands upward above threshold) and the branching follower in dB, with Auto release | `MultiCompDsp.cpp:730-732`, `Compression.h:18-44`, `:89-118` | a few flops |
| 10 | Upward lift (Phase 2.1 U): its own follower; snapped to 0 below 1e-6 dB when off | `MultiCompDsp.cpp:736-756`, `Upward.h:220-231` | only when on or decaying |
| 11 | Gain: `pow(10, dB/20)`, skipped only when the total is exactly 0 dB | `MultiCompDsp.cpp:758-759`, `:31-34` | **1 `pow` per band per sample whenever the follower isn't exactly 0** |
| 12 | Apply to the band's channel(s), M/S encode/decode for Mid/Side bands; store `previousOutput` for Feedback | `MultiCompDsp.cpp:761-784` | |
| 13 | Dynamic phase (Wave 2): gains recorded per band per sample; the delayed input runs through an L/R shelf cascade (and an M/S one only when a band is Mid/Side); 20 ms blend to the LR 24 bands while Solo/Mute is in use | `MultiCompDsp.cpp:787-796`, `:824-875`, `ShelfCascade.h:155-185` | per shelf per channel while gains differ: 2 `sqrt` + 2 divisions; L and R computed separately even when their gains are equal |
| 14 | Wet and Dry sums (Dry = split bands before compression, so in phase with Wet in LR modes) | `MultiCompDsp.cpp:803-807` | |
| 15 | Wet/Dry/Output/bypass mix against the delayed input; switch fade for structure changes (50 ms debounce, 2 ms fade, hold until refilled) | `MultiCompDsp.cpp:995-1030`, `:389-431` | 1 `%` per sample (`:1003`) |
| 16 | Output limiter (Limit output): shared `TruePeakLimiter` | `MultiCompDsp.cpp:1025-1026` | +104 samples at 48 kHz; see `comp.md` |
| 17 | GR history (only while the editor shows it), meters | `MultiCompDsp.cpp:879-906`, `:810-818` | n.a. when closed |

Total latency = Linear's 2559 (if Linear) + the largest band Look + the limiter's (`MultiCompDsp.cpp:206-211`); reported when it changes (`MultiCompProcessor.cpp:697-698`). `ScopedNoDenormals` is set (`MultiCompProcessor.cpp:660`).

**Measured CPU (48 kHz, 128 samples).** 4 bands LR 24 at threshold −30 dB (always compressing): 2.31-2.42 %; 8 bands 6.74 %; LR 48 4 bands 2.53-2.66 %; Linear 4 bands 3.46 %, 8 bands 6.92 % (`multicomp.txt`, `multicomp-w2b.txt`). At the defaults (threshold 0 dB, so nothing compresses and `pow` is skipped) 1.74 % in the same run as 2.31 %. So each band costs about as much as a whole Soul Comp (0.5-0.56 %), and the difference between compressing and idle (about 0.5 % for 4 bands) is mostly the per-band `pow`. Note the "defaults" CPU row never runs `pow`, so it understates real use.

## 2. Usual and best methods

| Block | Ours | Usual method | Best known method | Verdict | Source |
|---|---|---|---|---|---|
| LR split | cascade of splits; separate SVF chains for low and high | LP² and HP² per split | HP = AP − LP: one LP² chain plus the all-pass, which shares the first LP stage's state; same response, fewer filters | **should change** (P6-MULTICOMP-3, -4) | [1], [2] |
| All-pass compensation | each lower band through each upper crossover's all-pass (O(N²): 3 at 4 bands, 21 at 8) | same | same for exact per-band shapes; a tree split needs fewer all-passes but changes band shapes (model below); summing after the gains (O(N)) changes the gain/phase order | fine | [1] |
| Crossover modulation | TPT SVF, log-Hz smoothing, per-sample coefficients while moving | biquads (zipper) | TPT SVF | best | [3] |
| Mixed slopes | each lower band through the all-pass of each crossover's own order | | same | best | `docs/multicomp.md` W2b |
| Linear-phase split | Kaiser sinc per crossover, complementary differences, N convolutions, uniform partitions of 512 | FIR bank, FFT convolution | N−1 convolutions (the last band is delay − L), time-distributed partition work, a real FFT (not complex) | **should change** (P6-MULTICOMP-6, -7, -8) | [4], [5] |
| Dynamic phase | shelf cascade (no split), LR 24 detectors | Pro-MB's "dynamic filtering" (inferred) | LSP's documented "Modern" mode is the same idea: shelving filters set to each band's gain | best | [6], [7] |
| Detector | one-pole mean square, louder channel, one `log10` per band | same | skip the `log10` when the level is provably below the knee; a frequency-independent envelope for low bands | **should change** (P6-MULTICOMP-1, -10) | [8], [9] |
| Gain | `pow` per band per sample, skipped only at exactly 0 dB | same | snap the envelope to 0 when it's negligible so the skip triggers; `exp` instead of `pow` if measured faster | **should change** (P6-MULTICOMP-2) | `comp.md` P6-COMP-1 |
| Feedback detect | reads the band output after Gain and Auto make-up | VCA output before make-up | before make-up | **should change** (P6-MULTICOMP-9) | `comp.md` [1] |
| Oversampling | none | none or 2x/4x option | 2x/4x option (Pro-MB) for fast attacks | missing (P6-MULTICOMP-12) | [10] |
| Lookahead | per band, latency = largest Look; a change re-latches latency (fade + refill silence) | fixed lookahead latency | Pro-MB: per band up to 20 ms inside a fixed 20 ms latency | fine; latency jumps on Look edits (P6-MULTICOMP-13) | [11] |

**HP = AP − LP (should change).** For a Linkwitz-Riley pair, LP² + HP² is the all-pass of the Butterworth section (LR 24: `D(-s)/D(s)`; LR 48: the product of the two sections' all-passes). So the high branch can be taken as `AP(x) − LP²(x)`. The SVF gives the first all-pass section for free from the first LP stage's band output (`x − 2k·band`, same input, same coefficients). That is 2 ticks per LR 24 split instead of 4, and 5 per LR 48 split instead of 8. The structure is from mystran's and matt42's posts in the KVR N-band LR thread [1]. Checked in Python against a copy of `MinPhaseCrossover::process` on noise: bands identical to 1e-15 (double rounding), sum flat to 3e-14 dB, a 10 Hz sine into a 6 kHz split gives the same high-band residue. SVF ticks per channel: 4 bands LR 24 15 → 9, LR 48 30 → 21; 8 bands LR 24 49 → 35, LR 48 98 → 77. As a side effect, low + high equals the all-pass exactly even while a crossover moves. A tree split (Vicanek's "allpasses close to the root") would cut 4-band LR 24 to 8 ticks, but the model shows it changes band shapes (band 0 gains the next crossover's low-pass: up to 8.6e-3 difference at 8 bands), so it isn't proposed.

**Detector `log10` (should change).** The gain computer returns exactly 0 when the level is below threshold − knee/2 (or above it with a slope of exactly 0, at 1:1). Comparing the mean square against `10^((thr − knee/2)/10)` with a small safety margin decides this without the `log10`. Exact, as long as Upward is off and the threshold and knee are settled.

**Gain `pow` (should change).** The follower releases geometrically and never reaches exactly 0: the model gives 1.9 s to fall below 1e-6 dB at 120 ms release, but 85 s to reach 0 through denormal flushing (711 s at 1 s release). So after any compression the `pow` runs every sample for minutes. The upward follower already snaps below 1e-6 dB (`MultiCompDsp.cpp:754-755`); the downward one doesn't.

**Linear phase (should change).** JUCE's fallback FFT, used on Windows (no IPP, MKL or FFTW is configured in our CMake files), does a real transform by building a complex array of the full size and running a full complex FFT; on macOS vDSP is used [5]. All convolution work runs in one callback every 512 samples, so at 128-sample blocks one callback in four carries all of it; Battenberg and Avižienis describe spreading it across callbacks [4]. And the last band is `delta − L(N−1)`, so it can come from the delayed input minus the last low-pass output without its own convolution.

## 3. Performance

Counts are per band per sample unless said otherwise; "4 bands" is the common use.

| # | Hot spot | Where | Estimated gain | Output |
|---|---|---|---|---|
| a | `10·log10` of the level every sample, in every band, compressing or not | `MultiCompDsp.cpp:714`, `:725` | 4 `log10` per sample at 4 bands, 8 at 8. Below the knee (most of the time for most bands on a mix) a compare against a cached linear threshold decides `target = 0` without it: an estimated 10-15 % of the band loop | bit-exact (§2, P6-MULTICOMP-1) |
| b | `pow(10, dB/20)` every sample while the follower is not exactly 0, which after any compression lasts for minutes | `MultiCompDsp.cpp:758-759`, `:31-34` | the measured gap between compressing and idle, about 0.5 % for 4 bands, is mostly this; snapping the follower to 0 below 1e-6 dB (as the upward one already does, `:754-755`) brings most of it back once the band has released | changes output (a gain of 1e-6 dB, 1.2e-7 linear, becomes exactly 1) |
| c | Low and high paths of each split tick the same first SVF stage with the same input and coefficients, from the same reset (`MinPhaseCrossover.h:138-146`, `:55-71`), so their states stay identical | `MinPhaseCrossover.h:138-146` | 1 tick per split per channel: 3 of 15 at 4 bands LR 24 (20 % of the split), 7 of 49 at 8 bands | bit-exact (`core.md`) |
| d | HP = AP − LP for the rest of each split | §2 | 15 → 9 ticks at 4 bands LR 24, 30 → 21 at LR 48 (with c counted) | changes output (rounding, 1e-15) |
| e | 11 smoothers stepped per band per sample (`next()` plus a settled compare each) | `MultiCompDsp.cpp:598-608` | a per-band "something moving" flag set when a target changes: about 5 % of the band loop | bit-exact |
| f | Integer `%` with a run-time divisor: 2-4 per band per sample with any lookahead (`:622-623`, `:653`, `:660`), the bypass ring (`:945`), the mix (`:1003`), plus the shared limiter (see `limit.md` §3 d) | as listed | about 20 `idiv` per sample at 4 bands with lookahead; compare-and-wrap | bit-exact (P6-COMP-2) |
| g | A mono bus is copied to two channels and processed as stereo: crossovers, detectors, gains and shelves all run twice | `MultiCompDsp.cpp:943-957` | half the cost on mono tracks (bass, kick, vocal), the most common multiband targets after the master | bit-exact when the right channel's output is discarded and the left is identical (it is: same input, same arithmetic) |
| h | Dynamic phase: shelf coefficients (2 `sqrt`, 2 divisions per shelf) are computed for L and R separately even when a stereo band gives them the same gain | `ShelfCascade.h:155-185`, `MultiCompDsp.cpp:792-793` | half the shelf coefficient work for stereo bands | bit-exact (same inputs) |
| i | Linear phase: complex FFT of full size for real data on Windows, all partitions in one callback in four, N convolutions where N−1 suffice | `LinearCrossover.cpp:221-298`; §2 | a real FFT halves the transform work; the last band free saves 1/N of the convolutions (25 % at 4 bands); spreading evens the callback peak (the figure that matters for dropouts) | real FFT: changes output (float rounding); last band: changes output (rounding); spreading: bit-exact |
| j | Band loop order: each band runs over the whole chunk before the next (`:596`), its state in registers; the band buffers are `maxBands × 2 × maxChunk` doubles (16 KB at 8 bands), in L1/L2 | | already cache-friendly | |

Already good: no oversampling (none is needed for a band compressor at normal attack times); detector EQ, upward and dynamic phase cost nothing when off; crossover coefficients are only recomputed while moving; the key split runs only when a band needs it (`:968-969`); denormals are flushed (`MultiCompProcessor.cpp:660`); all buffers are allocated in `prepare` (`MultiCompDsp.cpp:63-108`); structure changes fade out, swap and refill (`:389-431`).

## 4. The leaders

Who is most used: Pro-MB tops 2026 multiband roundups, with Waves C6, Ozone's and Neutron's dynamics, Multiband X6 and DynOne after it [12], [13]; Xfer OTT is the free multiband most producers use, and Ableton ships it as a preset of Multiband Dynamics [14], [15]. The market report (§8) covers Pro-MB and OTT in more depth; the Phase 4 items closed the gaps it found (upward, lookahead, M/S, dynamic phase).

### Paid

| Plugin | Why most used | What sets it apart | How (documented / inferred) | Ours |
|---|---|---|---|---|
| FabFilter Pro-MB | top of the roundups [12], [13] | Dynamic Phase (no phase shift until a band acts), Linear and Minimum phase; free-floating bands (a band can sit anywhere, not only side by side); oversampling; 20 ms lookahead; expand and upward modes | documented: the three modes, the oversampling trade-off and zero-latency advice [6], [10]. Inferred: Dynamic Phase is a dynamic filter per band | equal on Dynamic phase (Phase 4), Linear, lookahead, upward; **missing**: oversampling (P6-MULTICOMP-12); free-floating bands (out of scope: our bands tile the spectrum by design) |
| Waves C6 | in every list since C4 [12] | 4 bands plus 2 floating EQ-style bands; ARC; Range per band | documented by Waves (not fetched; market report [28]) | equal: the floating bands are Soul EQ's dynamic bands |
| iZotope Ozone / Neutron Dynamics | in the roundups [12] | up to 4 bands, peak/RMS detection per band, Parallel per band, linear-phase or min-phase splits, "Learn" crossovers | documented in the iZotope manuals (not fetched) | equal: per-band RMS size and Wet/Dry; Learn is EQ-side |
| Logic Multipressor (stock) | Logic's multiband | 4 bands, expander per band, Lookahead, Peak/RMS | documented in Apple's Logic Pro effects guide [16] | equal |
| Cubase Multiband Compressor (stock) | Cubase's | 5 bands, Live mode (no lookahead) or with lookahead, soft clip | documented by Steinberg (not fetched) | equal |

### Free

| Plugin | Why most used | What sets it apart | How | Ours |
|---|---|---|---|---|
| Xfer OTT | the most used free multiband [14], [15] | three bands of linked upward and downward compression, Depth, Time | documented [14], [15]; it's a preset of Live's Multiband Dynamics | equal: Upward (Phase 2.1 U) and Depth cover its sound |
| Ableton Multiband Dynamics (stock) | Live's multiband, the base of OTT | three bands, above and below thresholds per band, upward and downward each | documented [17] | equal |
| LSP Multiband Compressor | the main open-source one | Classic mode (crossover + all-pass) and Modern mode (each band a pair of dynamic shelves) | documented [7] | equal: Classic is our LR mode, Modern is our Dynamic phase |
| TDR Nova (free) | the most recommended free dynamic EQ, often used as a multiband [12] | 4 dynamic bands plus wideband, parallel structure | documented by Tokyo Dawn (not fetched) | equal (Soul EQ's dynamic bands) |

## 5. Common mistakes

| Mistake | Why it matters | Ours | Source |
|---|---|---|---|
| Butterworth split instead of Linkwitz-Riley | +3 dB at each crossover | OK: LR 24 and LR 48 | [1], [2] |
| More than two bands without all-pass compensation of the lower bands | the sum isn't all-pass: notches near the crossovers | OK: `MinPhaseCrossover.h:148-165`; measured flat within 0.03 dB (`docs/multicomp.md`) | [1], [2] |
| Biquads modulated per block when crossovers move | zipper, instability | OK: TPT SVF with log-Hz smoothing | [3] |
| Dry signal taken before the split in a minimum-phase design | parallel mix combs at the crossovers | OK: Dry is the split bands before gain (`MultiCompDsp.cpp:806-807`) | market report §8 |
| Lookahead delaying the detector instead of the audio, or bands with different latencies | gain arrives late, or bands misalign in the sum | OK: audio waits the largest Look, each detector the difference (`:617-664`) | |
| Linear-phase split with a short FIR at low crossovers | poor low-band separation, or pre-ringing | fine: 4095 taps (85 ms) Kaiser β 10, nulls under −90 dB; pre-ringing is inherent to linear phase and documented in the manual | [4] |
| Short RMS window on the low band: the detector ripples at twice the bass frequency and the gain modulates it | bass THD | **partly**: one-pole mean square per band (`:710-711`), the low band's default RMS size as the others; THD at 100 Hz measured in `bench-2026-11-17.md` | [8], [9] |
| Feedback detector reading the output after make-up | make-up changes the amount of compression | **MISTAKE** `MultiCompDsp.cpp:783-784` with `:640-641` (stores the gained band, Gain included) | [8], `comp.md` |
| Solo and mute switching without a fade | clicks | OK: 20 ms blend | `docs/multicomp.md` |
| Band count or crossover-type change without a fade | clicks, stale state | OK: debounce, fade, refill (`:389-431`) | |
| Allocation when the band count changes | dropouts | OK: everything sized for 8 bands in `prepare` (`:63-108`) | |
| Convolution work bunched in one callback | CPU spikes at small blocks | **MISTAKE** (perf) `LinearCrossover.cpp:221-298` | [4] |
| Denormals in idle bands' filters | CPU spikes | OK | |
| Envelope that never reaches 0, keeping `pow` alive | wasted CPU | **MISTAKE** (perf) `:758-759` | §2 |

## 6. Proposed Phase 6 items

**P6-MULTICOMP-1. Skip the detector's `log10` below the knee.** Kind: performance. Priority: high. Effort: S. **Bit-exact.** No approval. Cache `10^((thr − knee/2)/10)` per band while threshold and knee are settled; when the mean square is under it by a margin (say 1e-6 relative) and Upward is off, the target is exactly 0 without the `log10`; otherwise compute as today. Test: every legacy render bit-identical; CPU of 4 bands on a mix with Threshold −20 dB.

*As built* (30 November 2026): while a band's threshold, ratio and knee are settled and its Upward is off, its mean square is compared with `quietBelow`, the smallest mean square the static curve compresses, found by bisection over the doubles when those settings change (`quietBelowFor`, as P6-CORE-10's `smallestLevelOverDb`); under it the target is exactly 0 and no `log10` runs. No margin is needed: the curve never falls as the level rises, so the compare is the dB test to the bit. Every revision. MultiComp's share of P6-COMP-2 went in with it: the lookahead rings, the bypass ring and the Dynamic phase read wrap by comparison, not `%`. Test: `tests/MultiCompP6Tests.cpp` renders today's engine at revision 0 against a frozen v1.7.4 copy (`tests/LegacyMultiCompV174Dsp.*`): the four crossover types, eight settings sets (Feedback with Gain and make-up, the four channel modes, Upward with expansion and Depth and Time, a sidechain, per-band lookahead and detector EQ, seven bands with Solo, brickwall ratio, Active off and Mute), variable blocks, settings moving half-way, on a programme whose levels cross every knee, to the bit. CPU, the same-run `multicomp p6 cpu` rows (run 46460907221, 48 kHz, 128 samples, stereo, 4 bands at the defaults, median of 5; these include MULTICOMP-11 and COMP-2's share): Threshold 0 dB, every band under its knee, v1.7.4 1.566 % against today 1.239 % (−21 %); Threshold −20 dB, compressing, 1.835 % against 1.530 % (−17 %).

**P6-MULTICOMP-2. Snap the downward follower to 0 below 1e-6 dB.** Kind: performance. Priority: high. Effort: S. **Changes output** (by under 1.2e-7 linear); old projects keep today's follower through `stateVersion`. No approval. Same rule the upward follower uses (`MultiCompDsp.cpp:754-755`). Expected: the `pow` stops within 2 s of the last compression instead of 85-711 s; most of the 0.5 % gap between compressing and idle on material that compresses only now and then. Test: a burst then silence: after 2 s the band's gain is exactly 1; the CPU row "after a burst".

**P6-MULTICOMP-3. One tick for the shared first stage of each split.** Kind: performance. Priority: high (shared: MultiComp, Gate, Limit). Effort: S. **Bit-exact.** No approval. `core.md`'s crossover item. Test: crossover unit tests bit-identical; every legacy render of the three plugins.

**P6-MULTICOMP-4. High band as all-pass minus low-pass.** Kind: performance. Priority: medium. Effort: M. **Changes output** by float rounding only (1e-15 in double); old projects keep the current split through `stateVersion` (the old code stays in `MinPhaseCrossover`). No approval. §2. Expected: 15 → 9 SVF ticks per channel at 4 bands LR 24 (with item 3), 98 → 77 at 8 bands LR 48. Test: band responses within 1e-12 of today's; sum flat; low + high equal to the all-pass during a crossover sweep.

**P6-MULTICOMP-5. Mono buses processed once.** Kind: performance. Priority: medium. Effort: M. **Bit-exact.** No approval. When the main bus is mono and no band is Side or Right-only, run one channel and copy (`MultiCompDsp.cpp:943-957`). Expected: about half of MultiComp's cost on mono tracks. Test: mono render identical to today's left channel; the mono-bus test.

*As built* (30 November 2026), as planned below, with one simplification: only the costly right-channel work is skipped (the main crossover, LR or linear; the right detector EQ when the detector doesn't hear the sidechain; Dynamic phase's L/R shelves; the output mix). The cheap right-channel state (the mean square, the rings, `previousOutput`) keeps running on the left's values, so going back to stereo only copies the crossovers' channel, the L/R shelves (`processChunk`) and a band's detector EQ (`rightEqBehind`). **Correction to the plan, found by CI** (run 46452357266): the switch the other way is not exact. After a stereo stretch v1.7.4's right channel has its own state, and it goes on feeding the left (the louder channel's level, the linked limiter) until it settles, which an IIR state never does to the bit. So the mono path runs only while `rightInSync`: from `prepare` or a configuration change (which clear every state), or a host reset for the LR and Dynamic crossovers (a reset doesn't clear the linear convolver), until the first chunk that isn't on the mono path. A mono track, the case that matters, is mono from its first block. `MinPhaseCrossover::process` takes a channel count and `copyChannelState`; `LinearCrossover::process` takes `mono` and `copyLeftToRight` (no allocation); Gate and Limit call them as before. Every revision. Test: `tests/MultiCompP6Tests.cpp`, a mono bus against the frozen v1.7.4 copy fed the same mono input, the four crossover types and nine settings sets (including Left, Right and Side bands, which take the stereo path; Mid bands with Feedback, the detector EQ and the limiter; a stereo sidechain through the detector EQ), to the bit; and a render that goes mono, stereo, mono, stereo on a programme whose right differs, with a band turned Left for a stretch, to the bit on both channels; and stereo, a reset, then mono, for the four crossover types, to the bit. CPU, the same-run `multicomp p6 cpu` mono row (run 46460907221, a mono bus, Threshold 0 dB, otherwise as MULTICOMP-1's rows): v1.7.4 1.562 % against today 1.037 % (−34 %, against −21 % for the same settings on a stereo bus).

**P6-MULTICOMP-6. Linear phase: the last band from the delayed input.** Kind: performance. Priority: medium. Effort: S. **Changes output** (rounding); old path by `stateVersion`. No approval. Band N−1 = delayed input − L(N−1) output, so one convolution fewer. Expected: 25 % of convolution work at 4 bands, 12 % at 8. Test: null against today's bands below −120 dB; sum identity.

**P6-MULTICOMP-7. Linear phase: spread partition work across callbacks.** Kind: performance. Priority: medium. Effort: M. **Bit-exact** (the same products, summed in the same order, at different times). No approval. Battenberg and Avižienis's time-distributed scheme [4]: compute the frequency-domain products of past partitions ahead, one share per callback. Expected: the worst callback at 128 samples falls to about a third (measured as the max, not the mean). Test: renders identical; FancyBench's per-callback maximum.

**P6-MULTICOMP-8. Linear phase on a real-input FFT (shared convolution path).** Kind: performance. Priority: medium. Effort: M. **Changes output** (float rounding of a different FFT); old path kept. No dependency if written on `fancy-core`'s own real FFT (`core.md`'s shared convolution item); IPP or pffft would need approval. Expected: about half of the FFT time on Windows. Test: null below −120 dB against today's; CPU row "Linear 4 bands".

**P6-MULTICOMP-9. Feedback detection reads the band before its Gain and make-up.** Kind: correctness. Priority: medium. Effort: S. **Changes output** in Feedback mode with a band Gain other than 0 dB; old path by `stateVersion`. No approval. Store the band times its reduction only, without `gainDb` (`:783-784`). Same fix as P6-COMP-5. Test: Feedback, band Gain +6 vs 0 dB: identical gain-reduction trace.

*As built* (30 November 2026): **revision 1** (MultiComp's first): a Feedback band with Gain (or make-up) other than 0 dB feeds back the band after its gain change, `depth (lift - reduction)` in dB, in its channel mode, not after `gainDb`; at 0 dB of Gain the two are the same number, so nothing else changes. Revision 0 keeps v1.7.4's. Test: `tests/MultiCompP6Tests.cpp`, a Feedback band, Stereo and Mid, LR 24 and Dynamic phase, Gain +6 dB with Auto make-up against plain: the band's per-block gain reduction is identical at revision 1 and differs at revision 0; revision 1 with a Feedback band at 0 dB renders as v1.7.4 to the bit.

*A/B step 1* (5 December 2026: FancyBench `revisions`, build of run 46702352700, on the user's eight clips; figures are the difference's worst 400 ms window against the signal, where step 1 of section 5's rule needs −60 dB or lower): **may be heard** on all eight. Band 2 at −30 dB with Feedback detect on and Gain +6 dB: the new engine is 0.3 to 1.8 dB louder, worst window −11.9 to −20.2 dB. Extreme (bands 1 and 3 the same, band 3's Gain −6 dB, band 2's Auto make-up on): 2.4 to 4.3 dB louder, worst window −3.5 to −8.6 dB. As COMP-5: the intended change, big enough to be heard. Steps 2 and 3 (`difference.wav`, then ABX) are the user's.

*A/B steps 2 and 3* (6 December 2026, the user, Lacinato ABX, `old.wav` against `new-matched.wav`, 16 trials, 12 or more right = heard): the chop: 8/16 (p = 0.60), **not heard**, so the improvement ships.

**P6-MULTICOMP-10. A ripple-free detector option for low bands.** Kind: quality. Priority: low. Effort: M. **Needs a parameter** (or a per-band choice; approval); default keeps today's, so old projects are bit-exact. Same quadrature envelope as P6-COMP-7, on the band itself (a band is narrow, so a Hilbert pair over its range is short) [9]. Test: 60 Hz sine in band 1, 10 dB GR, Attack 1 ms, Release 50 ms: THD at least 10 dB under today's.

**P6-MULTICOMP-11. Skip settled smoothers per band.** Kind: performance. Priority: low. Effort: S. **Bit-exact.** §3 e. Test: legacy renders identical.

*As built* (30 November 2026): a band's eleven smoothers are checked once per chunk (targets change only between chunks); when all are settled their values are read once and `next()` isn't called. Every revision. Test: as P6-MULTICOMP-1.

**P6-MULTICOMP-12. Oversampling option (2x, 4x).** Kind: feature. Priority: low. Effort: M. **Needs a parameter** (approval); default Off keeps old output. Pro-MB offers it [10]; it matters only for very fast attacks on high bands. Expected cost: about 2x and 4x the band loop. Test: a 10 kHz tone, Attack 0.1 ms, 12 dB GR: aliasing under −90 dBFS at 4x (as Soul Comp's 4x).

**P6-MULTICOMP-13. Keep the latency fixed while Look moves.** Kind: quality. Priority: low. Effort: S. **Changes output** only while Look is edited; no parameter. Today a Look change re-latches the latency with a fade and a silent refill (§2). Pro-MB keeps a fixed 20 ms when lookahead is on [10]: report the 20 ms maximum whenever any band's Look is above 0 and pad the rest, so editing Look no longer gaps the audio. Old projects keep today's latency rule. Test: automate Look 0-20 ms on band 2: no silent gap; the reported latency stays constant.

### Plans for P6-MULTICOMP-5 and 7 (30 November 2026)

Written before any code, from `MultiCompDsp.cpp`, `MinPhaseCrossover.h` and `LinearCrossover.cpp` as they are after step 2.

#### P6-MULTICOMP-5: mono buses processed once

**Why it is exact.** On a mono bus `processChunk` copies the one input to both channels, and only channel 0 is written back. Every stage treats the two channels alike, so the right channel holds the same numbers as the left, and the left output doesn't need it, except where a stage mixes the channels:

| Stage | Mixes the channels? | In the mono path |
|---|---|---|
| Crossovers (LR 24, LR 48, Dynamic's detectors) | no | run channel 0 only |
| Linear crossover | no | run channel 0 only |
| A Stereo band's level: `max (ms0, ms1, floor)` | yes, but `ms0 == ms1` | `max (ms0, floor)`, the same number |
| A Mid band: `0.5 (dL + dR)` and `0.5 (aL + aR)` | yes | `0.5 (x + x)` is `x` exactly, and the side is 0, so left = `x g + 0` = `x g`: run as now with the right values taken from the left |
| Left, Right and Side bands | yes, and the channels then differ (one is compressed, the other not) | **not in the mono path**: the chunk runs as today |
| Sidechain (key) | its own two channels | unchanged: the key stays stereo |
| Feedback | per channel, symmetric | channel 0's `previousOutput` only |
| Dynamic phase's L/R cascade | no; its M/S cascade only runs for Mid/Side bands | channel 0; a Mid band uses the M/S cascade with side 0, as now |
| Output limiter (linked) | yes, `max` of the two | feed `out[1] = out[0]`, which is what it gets today |

So the rule is: **mono path when `numMain == 1` and every band in use is Stereo or Mid**; otherwise today's code, unchanged. (The research's "no Side or Right-only band" was close; Left must be excluded too, since a Left band leaves the right channel uncompressed and the linked limiter would then hear a different right.)

**Changes.**
1. `fancy::dsp::MinPhaseCrossover::process` gains a channel count (1 or 2, default 2) and `copyChannelState (from, to)`. `LinearCrossover::process` the same (channel 0 only, and its key channels as now), with a copy of input, output and history. Gate and Limit call them unchanged.
2. `MultiCompDsp::processChunk`: decide `mono` once per chunk; fill and filter channel 0 only; pass `mono` to `compressBand` and `processDynamic`; in the mix loop compute channel 0 and copy it to `out[1]` before the limiter.
3. `compressBand (b, n, keyAvailable, mono)`: in mono, the right values are the left's (`inRight = inLeft`, `sourceRight = sourceLeft` unless the detector listens to the key, the right lookahead ring and detector EQ channel skipped, `meanSquare[1]` not updated and the Stereo level `max (ms0, floor)`, `wetRight` and `dryRight` not accumulated).
4. **Switching between mono and stereo** (a bus layout change, or a band becoming Left, Right or Side): at the first stereo chunk after mono chunks, copy channel 0's state to channel 1 everywhere it was skipped (both crossovers' main channels, the lookahead and detector rings, detector EQ filters and tilt, `meanSquare`, `previousOutput`, Dynamic's L/R cascade). That is exactly the state the stereo copy would have had, so even a switch mid-stream renders as v1.7.4.

**Tests.** Against `LegacyMultiCompV174Dsp` fed the same mono input (`numMain = 1`): the four crossover types, Stereo and Mid bands, Feedback, Upward, lookahead, detector EQ, a stereo sidechain, the limiter, settings moving, to the bit. The fallback: Left, Right and Side bands on a mono bus, to the bit. A render that goes mono, stereo, mono (and a band switched to Left and back) against the legacy, to the bit. The host harness's mono-bus test. CPU: the same-run row, mono against stereo; expected a little over 40 % less on a mono track (the crossover and band loop halve; the per-chunk overhead doesn't).

**Effort.** M: about 150 lines, half in the two crossovers. No parameter, revision or state change.

#### P6-MULTICOMP-7: spreading the linear-phase work across callbacks

**What the research got wrong: it can't be bit-exact.** `LinearCrossover::convolve` sums the partitions from the newest (p = 0, the block just transformed) to the oldest, in float. The time-distributed scheme computes the older partitions' sum (p = 1 to 7) during the callbacks before a boundary and adds the newest at the boundary, because the newest block only exists then. Float addition isn't associative, so the result differs by rounding: about 1e-7 relative, below −130 dB, but not to the bit. It is a *changes* item, for new instances only through the DSP revision.

**What it would save.** Today every 512 samples (at 48 kHz; every fourth callback at 128) one callback does, for 4 bands on a stereo main: 2 forward FFTs of 1024 points and 8 convolutions, each 8 × 513 complex multiply-adds and one inverse FFT. Spreading the p ≥ 1 sums leaves at the boundary 2 forward FFTs and 8 × (1 × 513 multiply-adds + one inverse FFT). Counting operations (a 1024-point real FFT about 25 000, eight partitions of multiply-adds about 33 000), the worst callback falls from about 514 000 to 282 000, so by a third to a half depending on how fast the FFT is (JUCE's fallback FFT on Windows is the slow case), not to a third as section 6 said: the inverse FFTs stay at the boundary, since the next output sample is read straight after it. To bring the peak down to about a quarter, the inverse FFTs would have to move too, which costs one more partition of latency (512 samples, 10.7 ms at 48 kHz) for new instances. Nothing is gained at host blocks of 512 or more, where every callback holds a boundary.

**Options.**
- **A.** Do it now in `LinearCrossover`, behind MultiComp's revision 2: the p ≥ 1 sums in shares at quarter-partition points, no latency change. A third to a half off the worst callback, from 128-sample blocks down.
- **B (recommended).** Fold it into step 4's shared convolution engine (P6-CORE-3, with P6-MULTICOMP-8, which already moves this crossover onto the suite's own real FFT and already changes its output on Windows). The engine is then designed once with the distributed sums, and `LinearCrossover` isn't rewritten twice. Step 3 for MultiComp is then finished with P6-MULTICOMP-5.
- **C.** As A, and the inverse FFTs too, for one more partition of latency. Not recommended: Linear phase's latency is already 2559 samples (53 ms at 48 kHz), and its users chose it for transparency, not for its peak load.

**Decided** (user, 30 November 2026): **option B**. P6-MULTICOMP-7 moves to step 4, built into P6-CORE-3's engine; MultiComp's step 3 ends with P6-MULTICOMP-5.

Either way, the test is a null against today's bands below −120 dB, the latency unchanged (A, B), and FancyBench's per-callback maximum at 128 samples.

## 7. Sources

1. KVR DSP forum, "Splitting bands with Linkwitz-Riley": https://www.kvraudio.com/forum/viewtopic.php?p=7015649 ; and "Multiband crossover IIR design with allpass sum": https://www.kvraudio.com/forum/viewtopic.php?p=3985874
2. comp.dsp, G. Berchin on lp ± hp = ap for Linkwitz-Riley: https://www.dsprelated.com/showthread/comp.dsp/112896-1.php ; Rane note 160, "Linkwitz-Riley crossovers": https://www.fullcompass.com/common/files/539-LinkwitzRileyCrossovers.pdf
3. A. Simper (Cytomic), "Linear trapezoidal integrated SVF": https://cytomic.com/files/dsp/SvfLinearTrapOptimised2.pdf ; V. Zavalishin, The Art of VA Filter Design: https://www.native-instruments.com/fileadmin/ni_media/downloads/pdf/VAFilterDesign_2.1.0.pdf
4. E. Battenberg, R. Avižienis, "Implementing real-time partitioned convolution algorithms on conventional operating systems", DAFx 2011: https://www.dafx.de/paper-archive/2011/Papers/43_e.pdf
5. JUCE `juce_FFT.cpp`, fallback engine (tag `8.0.17-security`): https://github.com/juce-framework/JUCE/blob/master/modules/juce_dsp/frequency/juce_FFT.cpp
6. FabFilter Pro-MB help, processing mode: https://www.fabfilter.com/help/pro-mb/using/processingmode
7. LSP Multiband Compressor (Classic and Modern modes), KVR listing: https://www.kvraudio.com/product/lsp-multiband-compressor-by-linux-studio-plugins-project/details ; EasyEffects' mirror of its documentation: https://wwmm.github.io/easyeffects/multibandcompressor.html
8. D. Giannoulis, M. Massberg, J. D. Reiss, "Digital Dynamic Range Compressor Design: A Tutorial and Analysis", JAES 60(6), 2012: https://www.eecs.qmul.ac.uk/~josh/documents/2012/GiannoulisMassbergReiss-dynamicrangecompression-JAES2012.pdf
9. J. O. Smith, "Analytic signals and Hilbert transform filters": https://ccrma.stanford.edu/~jos/st/Analytic_Signals_Hilbert_Transform.html
10. FabFilter Pro-MB help, oversampling (and zero-latency advice): https://www.fabfilter.com/help/pro-mb/using/oversampling ; manual: https://www.fabfilter.com/help/ffpromb-manual.pdf
11. FabFilter Pro-MB help, overview: https://www.fabfilter.com/help/pro-mb/using/overview
12. MixingGPT, best multiband compressors 2026: https://mixinggpt.com/blog/best-multiband-compressor-plugins-2026
13. Music Industry How To, multiband compressors 2026: https://www.musicindustryhowto.com/multiband-compressor-vst-plugins/
14. KVR, Xfer OTT release: https://www.kvraudio.com/news/xfer-records-releases-ott-multiband-compressor-for-windows-and-os-x-vst-and-au-19972
15. Unison, OTT guide: https://unison.audio/ott-plugin/
16. Apple, Logic Pro effects guide (dynamics, Multipressor): https://support.apple.com/guide/logicpro/welcome/mac
17. Ableton Live audio effect reference (Multiband Dynamics): https://www.ableton.com/en/manual/live-audio-effect-reference/
