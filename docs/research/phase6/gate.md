# Soul Gate: Phase 6 DSP review

Code read: `plugins/gate/src/GateDsp.cpp`, `GateDsp.h`, `GateProcessor.cpp`, and from `fancy-core/include/fancy/dsp/`: `Detector.h`, `Svf.h`, `Smoother.h`, `MinPhaseCrossover.h`, `Compression.h` (`timeCoefficient`), `OutputCeiling.h`. Design note: `docs/gate.md` (with its "As built" sections), manual `docs/gate-manual.md`. Tests: `tests/GateTests.cpp`, `GateW1Tests.cpp` to `GateW3Tests.cpp`. CPU: `docs/measurements/gate.txt`, `docs/gate.md:463` (Wave 2), `:629` (Wave 3). Earlier research: `docs/enhancements.md` §9 (all nine Gate items built). Shared blocks reviewed in `comp.md` (the `DetectorFilter`, smoothers) are cross-referenced, not repeated. Python checks were run in a scratch folder outside the repo; their results are quoted where used.

## 1. What ours does

One loop, one sample at a time, both channels inside it (`GateDsp.cpp:665-1052`). Everything is double inside; rings are float.

| # | Block | Where | Cost / latency |
|---|---|---|---|
| 1 | Per-block constants: fade minimum (0.5 ms or 32 samples), attack/release steps, three `exp` for the Transient follower, two for the expander | `GateDsp.cpp:590-614` | per block |
| 2 | Lookahead or band-count switch: fade out 1 ms, swap, clear rings, fade in after refill | `GateDsp.cpp:623-653` | only on a switch |
| 3 | Smoothers: detector filter frequencies (`tan` via `updateFilters` only while moving), RMS size (`exp` only while moving), HP/LP blend, Pre-open (`lround` every sample), Range (linear gain, `log10` while moving), Duck and Upward blends, band depths | `GateDsp.cpp:667-702`, `Smoother.h:34-45` | about 11 `next()` per sample when settled |
| 4 | Input sanitise (non-finite to 0) and block peaks for the sidechain warning | `GateDsp.cpp:706-713`, `:18-21` | **both channels computed even when the bus is mono** (`in[1] = main[0]`) |
| 5 | Detector source: main or sidechain, L, R or both, Mid, Side; Host sync replaces it with `TempoTrigger`'s pulse | `GateDsp.cpp:715-732` | `trigger.process` one sample at a time when Host sync |
| 6 | 1 band: `DetectorFilter::filter` (SVF high-pass then low-pass, each blended in by a smoothed amount), then `levelDb`: one-pole mean square and `10·log10` | `GateDsp.cpp:734-742`, `Detector.h:23-40`, `Svf.h:37-47` | 2 SVF ticks and 1 `log10` per channel per sample, **ticks run even with both filters off** |
| 7 | 2-3 bands: `MinPhaseCrossover` (LR 24 or LR 48, compensated) on the audio and a second one on the detector, one sample per call; `levelDb` per band and channel | `GateDsp.cpp:743-769`, `MinPhaseCrossover.h:110-172` | 3 bands add 1.63x Comp (Windows) / 1.83x (Mac), `docs/gate.md:629` |
| 8 | De-bleed (1 band): "outside" level = level of `detectorIn − filtered`; Threshold raised by `deBleed × max(0, outside − inside)` | `GateDsp.cpp:796-805` | 2 more `log10` per sample when on |
| 9 | State machine per band and channel (one when linked): closed, opening, open, hold, closing; re-arming below Threshold; position ramps 0..1 linearly over Attack/Release | `GateDsp.cpp:50-128`, called `:838-844` | a few compares |
| 10 | Transient detector: 1 ms / 20 ms follower and 50 ms average of |x|, hit = rise ≥ Rise dB and level ≥ Threshold; `stepTransient` | `GateDsp.cpp:816-837`, `:130-179` | 2 `log10` per machine per sample when on |
| 11 | MIDI out events (opened / retriggered / shut), velocity from the window's peak, queued in a sorted fixed queue of 64 | `GateDsp.cpp:440-535`, `:846-863`, `:957-969` | per event |
| 12 | Gain curve: raised cosine of position, in dB, Range × (1 − s) (Gate) or Range × s (Duck), exact 0 when shut at −inf; cached while position and curve are still | `GateDsp.cpp:414-436`, `:867-877` | `cos` + `pow` per channel per sample only while ramping |
| 13 | Expander (Ratio < ∞): target `(level − Threshold)(ratio − 1)` dB, floored at Range, one-pole in dB with attack/release, then `pow` | `GateDsp.cpp:881-894` | **1 `pow` per channel per sample always**; Hold not applied |
| 14 | Upward: boost target min(Boost, over × (Up ratio − 1)) with Hold, one-pole in dB, `pow`; blended by `upBlend` | `GateDsp.cpp:899-942` | 1 `pow` per channel per sample; Upward measured 0.87 % = 1.15x Comp vs 0.62 % at defaults (`docs/gate.md:463`) |
| 15 | Writes: gain rings per band and channel, band audio rings, audio, filtered (Preview), open amount (a `cos` per band per sample) | `GateDsp.cpp:944-977`, `:954` | ring index by mask, no `%` |
| 16 | Read: audio at `now − D`, gain at `now − (D − Pre-open)`; Wet/Dry/Noise/Output mix; multiband sums bands (Dry = all-pass sum); bypass crossfade to the delayed input; switch fade | `GateDsp.cpp:980-1044` | latency D = 50 ms with Lookahead (2400 samples at 48 kHz), else 0 (`GateDsp.h:130`, `docs/measurements/gate.txt`) |
| 17 | Meters: `−20·log10(gain)` per channel twice at 1 band (`:1009` and `:1043`), per band and channel at 2-3 bands (`:1026`), and `20·log10` for the history each sample (`:1046`); history column division and atomic load each sample (`:544`) | `GateDsp.cpp:1009`, `:1026`, `:1043`, `:1046`, `:539-560` | **up to 5 `log10` per stereo sample, display only** |
| 18 | Output ceiling (`OutputCeiling`, the shared limiter), out of the path while Off | `GateProcessor.cpp:442`, `OutputCeiling.h:33` | its own latency when on (`GateProcessor.cpp:373-376`) |

`ScopedNoDenormals` is set (`GateProcessor.cpp:402`). Latency is re-reported when it changes (`GateProcessor.cpp:446-447`). CPU at defaults: 0.62 % at 48 kHz/128, 0.81x Comp (`docs/gate.md:463`); an older run gave 0.375 % = 0.97x Comp (`docs/measurements/gate.txt`). The benchmark uses Range −inf (`tests/GateTests.cpp:110-118`), so the closed gate has gain 0 and the meter `log10` calls of row 17 are skipped 80 % of the time (`GateTests.cpp:1299`): with a finite Range they run on every sample.

## 2. Usual and best methods

| Block | Ours | Usual method | Best known method | Verdict | Source |
|---|---|---|---|---|---|
| Level detection | peak (|x|²) or one-pole mean square, converted to dB every sample, compared with thresholds in dB | envelope follower compared in the linear domain (JUCE `NoiseGate`: `env > threshold`; Faust `gate_gain_mono`) | linear comparison; dB only where dB arithmetic is needed (expander, display) | **should change** (P6-GATE-7) | [14], [15] |
| Open/close logic | threshold + hysteresis + hold + re-arm state machine | the same (hold and hysteresis against chatter) | the same, plus a minimum re-trigger time (Drum Gate 2) | fine, but re-arming on an instantaneous peak detector is broken for positive Hysteresis (P6-GATE-2) | [13], [7] |
| Gain ramp | position ramps linearly; gain is a raised cosine in dB; 0.5 ms minimum | one-pole on linear gain (Faust: attack/release are time constants) | defined-time S-shaped ramp, lookahead so the attack can be slower; Pro-G adds 2x/4x oversampling | fine. Model: at the minimum 24-sample opening on an 18 kHz tone, energy above Nyquist is −52 dB (Range −inf) / −64 dB (Range −40) of the total; a linear-gain raised cosine would be −76 dB. Lookahead with a longer Attack is the cheaper fix, as Pro-G's own help says | [4], [6], [15] |
| Expander | branching one-pole on the gain in dB, hard knee, no Hold | JUCE: `pow(env/thr, ratio−1)` after ballistics; log-domain smoothing (Giannoulis) | log-domain smoothing with a hold or peak-hold detector and a soft knee | **should change**: no Hold gives detector ripple on bass (P6-GATE-3) | [14], [16] |
| Detector filters | 2nd-order SVF HP and LP (12 dB/oct), blended out | 12 dB/oct HP/LP or a band-pass with Q (Logic, Cubase) | 48 dB/oct (Pro-G) | fine; steeper slope is a feature (P6-GATE-11) | [5], [9], [12] |
| De-bleed "outside" signal | `input − filtered` | n.a. (ours is unusual) | the filter's own complementary output (Butterworth LP and HP are power-complementary) | **should change** (P6-GATE-8) | model below |
| Transient detector | fast follower vs 50 ms average, rise in dB | fast/slow envelope difference | spectral-flux onset detection; ML classification (Drum Gate 2, smart:gate) | fine for its cost | [17], [7], [8] |
| Lookahead | audio delayed 50 ms fixed; gain read Pre-open ahead | 1-10 ms (Ableton 0/1/10, Kilohearts 5, Pro-G 10) | same; latency kept small | fine, latency 5x the leaders' (P6-GATE-14) | [4], [10], [11] |
| Multiband split | two compensated LR crossovers (audio, detector) | LR crossovers | same; the detector needs no all-pass compensation | fine; redundant detector split with Main L+R (P6-GATE-6) | `MinPhaseCrossover.h:34-37` |
| Smoothing | one-pole that snaps to target | same | same | best | `Smoother.h:8-45` |
| Mono | both channels always computed | process the bus's channels | same | **should change** (P6-GATE-4) | |

**Level in dB every sample (should change).** In Level mode at Ratio ∞ (the default), the detector's level is used only for compares with `openDb` and `closeDb` (`GateDsp.cpp:53-56`, `:101`, `:115`) and for the history peak. `10·log10` is monotonic, so comparing the mean square with `10^(Threshold/10)` gives the same decisions. To make it bit-exact, the linear threshold should be the smallest double `T` with `10·log10(T) ≥ openDb`, found once per block by bisection on the same expression; that holds as long as MSVC's `log10` is monotonic, which the legacy render tests would prove. De-bleed moves the threshold per sample, and the expander and Upward need dB, so those paths keep `levelDb`. The history takes the column's max mean square and converts once per column.

**Expander without Hold (should change).** The expander's target follows the detector's instantaneous level (`GateDsp.cpp:883-891`). With RMS size 0 (the default) the level falls to −inf at every zero crossing, so the target drops to the floor each half cycle and the release coefficient pulls the gain down until the next peak. Model (scratch `expander.py`, `exphold.py`): a 50 Hz tone 5 dB under Threshold, Ratio 2:1, Attack 0.5 ms: THD −33 dB at Release 100 ms and −22 dB at Release 20 ms (100 Hz: −39 / −27 dB). Holding the target's maximum for Hold (20 ms default), exactly as Upward already does (`:918-928`), gives −148 dB. Pro-G's Hold applies to the expander too ([4]), and our manual says Hold keeps it open (`docs/gate-manual.md:29`), but in expander mode Hold does nothing to the audio.

**De-bleed's outside signal (should change).** For a 2nd-order Butterworth high-pass, `x − HP(x)` is `LP + k·BP`, which has a bump: at the corner it's 4.8 dB louder than the high-passed part, and two octaves up it's still only 8.9 dB under it (model `debleed.py`). So a wanted tone at 1.2x the Highpass frequency counts as bleed 2.7 dB louder than itself and raises the threshold by 2.7 dB at 100 %, and in-band energy inflates every bleed estimate. The same SVF already computes the low output; Butterworth LP and HP satisfy |LP|² + |HP|² = 1/(1+ω⁴) + ω⁴/(1+ω⁴) = 1, so using the complementary outputs gives an outside level that is 0 dB at the corner, −7 dB at 1.5x and −24 dB at 4x.

**Hysteresis on an instantaneous detector (should change).** The machine re-arms whenever `levelDb < openDb` (`GateDsp.cpp:53-54`) and leaves Open for Hold whenever `levelDb < closeDb` (`:101-105`). With RMS size 0 (the default) the level is |x|², which falls to −inf at every zero crossing. So below about 1/(2 × Hold) Hz, the hysteresis band does nothing: the machine is re-armed every half cycle, and in Closing a tone whose peaks hover around Threshold re-triggers once per cycle (each one a MIDI "retriggered" event, `:70-76`). Hysteresis exists to stop exactly this chatter. The fix is to run the state machine on a held level (the detector's peak held over a short window, for example the period of 20 Hz, or Hold, the way Upward already holds its target at `:918-928`), not on |x|². The expander's ripple (above) has the same root.

## 3. Performance

| # | Hot spot | Where | Estimated gain | Output |
|---|---|---|---|---|
| a | Meters and history: `−20·log10(gain)` per channel up to twice at 1 band (`:1009`, `:1043`), per band and channel at 2-3 bands (`:1026`), and `20·log10` for the history (`:1046`). All feed max or min reductions. `log10` is monotonic, so track the smallest gain and convert once per block (meters) or per column (history) | `GateDsp.cpp:1009`, `:1026`, `:1043`, `:1046`, `:538-548` | up to 5 `log10` per stereo sample, display only: an estimated 15-25 % of Gate at defaults with a finite Range | bit-exact (display values identical) |
| b | Level in dB every sample, only to compare with thresholds | `Detector.h:23-40`, `GateDsp.cpp:734-742` | 1 `log10` per channel per sample at 1 band, per band and channel at 2-3; the linear compare of §2 | bit-exact (P6-GATE-7) |
| c | The expander's `pow` every sample, even when its gain sits at exactly 0 dB (level above Threshold) | `GateDsp.cpp:892` | `pow(10, 0)` is exactly 1: skip it when `expander == 0.0` | bit-exact |
| d | Both detector SVFs tick with both cuts off | `Detector.h:23-40` | 2 ticks per channel per sample | bit-exact while off (P6-CORE-8) |
| e | A mono bus: the second channel is a copy (`in[1] = main[0]`) and everything runs twice | `GateDsp.cpp:706-713` | about half of Gate on mono tracks (kick, snare, toms: the common use) | bit-exact |
| f | 2-3 bands with the detector on the main input and no detector filters: the detector crossover splits the same signal as the audio crossover, only without the all-pass compensation | `GateDsp.cpp:743-769` | one crossover per channel; the level would then come from the compensated bands, whose magnitude is the same but whose phase differs, so the mean square differs slightly | changes output (P6-GATE-6) |
| g | The history column length: an atomic load and a division every sample | `GateDsp.cpp:544` | hoist per block | bit-exact |
| h | The open amount: a `cos` per band per sample for the light | `GateDsp.cpp:954` | keep the largest position, take one `cos` per block (the expression is monotonic in position on [0, 1]) | bit-exact |
| i | Pre-open: `lround` every sample even when settled | `GateDsp.cpp:679` | cache while settled | bit-exact |
| j | The transient detector: 2 `log10` per machine per sample when on | `GateDsp.cpp:816-837` | the rise test is a ratio of two levels: compare `fast ≥ slow × 10^(Rise/20)` in linear terms with the same bisection trick | bit-exact if done as in (b); otherwise changes output by rounding at the edge |

Already good: gain and audio rings use masks, no `%` (`:944-977`); the gain curve's `cos` and `pow` are cached while the position is still (`:867-877`); smoothers snap; the output ceiling is out of the path while Off; denormals are flushed (`GateProcessor.cpp:402`).

## 4. The leaders

Who is most used: 2026 gate roundups put FabFilter Pro-G near the top, with sonible smart:gate, Sonnox Oxford Drum Gate and DAW stock gates; GVST GGate and similar are the free picks [2], [3], [1].

### Paid

| Plugin | Why most used | What sets it apart | How (documented / inferred) | Ours |
|---|---|---|---|---|
| FabFilter Pro-G | top of the roundups [2], [3] | Gate, Expander, Ducker and Upward styles; Hold that applies to every style; lookahead up to 10 ms; sidechain filters to 48 dB/oct; MIDI triggering | documented [4], [6], [12] | equal on styles, MIDI and Upward; **worse**: Hold doesn't work in our expander (P6-GATE-3), filters are 12 dB/oct (P6-GATE-11), lookahead latency 50 ms (P6-GATE-14) |
| sonible smart:gate | first in a 2025 roundup [3] | sets threshold and timing by learning; classifies the wanted source (voice, drums) to ignore bleed | documented [8]. Inferred: a trained classifier | **missing** the learning and classification; our De-bleed and Auto threshold cover part of it. A classifier is out of scope (no ML dependency) |
| Sonnox Oxford Drum Gate 2 | in most drum-gate lists [2] | hits classified by timbre with machine learning, a confidence view; triggers from audio, sidechain or MIDI; adaptive decay by hit velocity; MIDI export | documented [7] | equal on MIDI in and out; **missing**: decay that follows each hit's level (P6-GATE-10); ML out of scope |
| Logic Noise Gate (stock) | Logic's gate | Threshold, Reduction, Hysteresis, Hold, Lookahead, sidechain HP/LP, Monitor | documented [5] | equal |
| Cubase Noise Gate (stock) | Cubase's gate | band-pass side filter with Q, Auto release, Live mode | documented [9] | equal (our HP/LP pair forms a band) |

### Free

| Plugin | Why most used | What sets it apart | How | Ours |
|---|---|---|---|---|
| Ableton Gate (stock) | Live's gate | Return (hysteresis), Flip (ducking), lookahead 0/1/10 ms, sidechain EQ | documented [10] | equal; our latency is longer (P6-GATE-14) |
| Kilohearts Gate (free) | free in Kilohearts' essentials | very simple, 5 ms lookahead | documented [11] | better |
| GVST GGate | the long-standing free pick [1] | light, fast | documented [1] | better |

## 5. Common mistakes

| Mistake | Why it matters | Ours | Source |
|---|---|---|---|
| No hysteresis or hold: chatter around Threshold | clicks, buzzing | partly: both exist, but hysteresis is defeated by the |x|² detector at RMS size 0 | **MISTAKE** `GateDsp.cpp:53-54`, `:101-105` (§2) |
| Gain switched without a ramp | clicks | OK: raised-cosine ramp with a 0.5 ms minimum (`:590-614`) | [15] |
| Fast attack with no lookahead: the transient's front is cut | dull drums | OK: 50 ms lookahead with Pre-open | [4] |
| Expander following an instantaneous detector | bass distortion (THD −22 to −33 dB in the model) | **MISTAKE** `GateDsp.cpp:883-891` | §2 |
| Comparing in dB per sample where a linear compare would do | wasted CPU | **MISTAKE** (perf) `Detector.h:23-40` | [14], [15] |
| Sidechain filter not applied to the detector only | audio coloured | OK: Preview listens to it only on request | |
| Gate closing to −inf with a hard 0, then denormals in the filters downstream | CPU spikes | OK: FTZ (`GateProcessor.cpp:402`) | |
| Lookahead changing the latency at run time | sync drift | OK: fixed D or 0 (`GateDsp.h:130`), re-reported on change | |
| Multiband gate with an uncompensated crossover on the audio | notches | OK: compensated audio split, Dry is the all-pass sum (`:1013-1016`) | |
| Mono processed as stereo | wasted CPU | **MISTAKE** (perf) `GateDsp.cpp:706-713` | |
| A "dBTP" ceiling that lets 0.05-0.2 dB through | overs | see P6-CORE-6 | `core.md` |

## 6. Proposed Phase 6 items

**P6-GATE-1. Meters and history in the linear domain.** Kind: performance. Priority: high. Effort: S. **Bit-exact.** No approval. §3 a. Expected: 15-25 % of Gate at defaults with a finite Range. Test: a unit test comparing every meter and history value with the old code; legacy renders identical.

*As built* (30 November 2026, every revision): the Gain meters keep, per block, the smallest gain above 0 and whether a gain of 0 came by, and convert once at the end (0 counts as 120 dB, as before); a history column keeps its largest mean square and its smallest gain the same way and converts when it is pushed. The conversions never fall as their value rises, so every value is the same to the bit. Test: `tests/GateP6Tests.cpp` compares every meter reading, light and column with a frozen v1.7.4 copy (`tests/LegacyGateV174Dsp.*`), fourteen settings sets, stereo and mono, still and moving. CPU (`gate p6 cpu`, run 46515685414, Windows, median of five, 48 kHz, 128 samples, Range −40 dB, the frozen v1.7.4 engine against a new instance in the same run; with GATE-4, 5, 7 and 13 and revision 1's held level): stereo 0.782 % to 0.590 % (−24 %), a mono bus 0.707 % to 0.488 % (−31 %), three bands 2.186 % to 1.816 % (−17 %).

**P6-GATE-2. Run the state machine on a held level.** Kind: correctness. Priority: high. Effort: S. **Changes output** (opening and closing times on bass, at RMS size 0); old projects keep today's machine input through the DSP revision (P6-CORE-1). No parameter: hold the detector's peak for the longer of Hold and 25 ms (the period of 40 Hz) before the compares. Test: a 60 Hz tone hovering ±1 dB around Threshold, Hysteresis 6 dB: today one retrigger per cycle, after the fix none; a kick track's open/close times within 1 ms of today's.

*As built* (30 November 2026, Gate's **revision 1**): not "the longer of Hold and 25 ms" as one window, which would need a sliding maximum as long as Hold (up to 2 s: megabytes at 384 kHz). The Level detector's machine hears the largest mean square of the last 25 ms (`heldLevelMs`, a monotonic queue per machine and band; 25 ms bridges the zero crossings of |x|² down to 20 Hz), and its own Hold is shortened by 25 ms, so the total hold is the longer of Hold and 25 ms. At the default Hold (20 ms) the gate stays open 5 ms longer. Not for the MIDI trigger, Host sync or Transient, which don't follow a level. Revision 0 keeps v1.7.4's. Model (`docs/research/phase6/gate-model.py`): a 60 Hz tone ±1 dB around Threshold, Hysteresis −6 dB, Hold 2 ms: 119 retriggers in 2 s for v1.7.4, none for revision 1 (at Hold 20 ms, none either way). Test: that case through `GateDsp` with MIDI out, one note-on at revision 1, over 50 at revision 0.

*A/B step 1* (5 December 2026: FancyBench `revisions`, build of run 46702352700, on the user's eight clips; figures are the difference's worst 400 ms window against the signal, where step 1 of section 5's rule needs −60 dB or lower): Threshold −30 dB, Hysteresis −6 dB: **may be heard** on seven clips; only the chords, which never reach Threshold, render identically. Worst window up to −9.8 dB; extreme (Hold 2, RMS size 0) up to +7.8 dB. The difference is when the gate opens and closes, not a level change (levels within 0.02 dB), so it's as loud as the signal wherever the two engines' timing differs. Steps 2 and 3 (`difference.wav`, then ABX) are the user's.

*A/B steps 2 and 3* (6 December 2026, the user, Lacinato ABX, `old.wav` against `new-matched.wav`, 16 trials, 12 or more right = heard): the break: **16/16, heard** (p < 0.0001). Preference: one blind shootout, the new one, which the user confirmed as the choice (6 December 2026: the blind test made them surer, though one trial isn't the rule's 16). **Ships** in revision 1.

**P6-GATE-3. Hold in expander mode.** Kind: correctness. Priority: high. Effort: S. **Changes output** in expander mode only; old path kept. No parameter. Hold the expander's target at its maximum for Hold, as Upward does (`GateDsp.cpp:918-928`). Expected: THD of a 50 Hz tone 5 dB under Threshold at 2:1 from −33 dB (Release 100 ms) to −148 dB (model). Test: that case in a unit test, THD < −100 dB; the manual's statement (`docs/gate-manual.md:29`) becomes true.

*As built* (30 November 2026, Gate's **revision 1**): the expander hears the same held level and keeps its target at its largest for Hold less 25 ms, as Upward holds its boost. Model: THD of a 50 Hz tone 5 dB under Threshold at 2:1 from −33 dB (Release 100 ms) and −22 dB (20 ms) to −156 dB, at the curve's −5.00 dB. Test: both Releases, THD under −100 dB at revision 1 and over −45 dB at revision 0, gain within 0.05 dB of −5.

*A/B step 1* (5 December 2026: FancyBench `revisions`, build of run 46702352700, on the user's eight clips; figures are the difference's worst 400 ms window against the signal, where step 1 of section 5's rule needs −60 dB or lower): expander, Threshold −30 dB, Ratio 2: **may be heard** on all eight. Release 100 ms: worst window −0.9 to −57.4 dB; Release 20 ms: −55.2 to +1.8 dB. Levels within 0.07 dB. Steps 2 and 3 (`difference.wav`, then ABX) are the user's.

*A/B steps 2 and 3* (6 December 2026, the user, Lacinato ABX, `old.wav` against `new-matched.wav`, 16 trials, 12 or more right = heard): the A#m loop: **12/16, heard** (p = 0.038, the threshold exactly). Preference: one blind shootout, the new one, which the user confirmed as the choice (6 December 2026: the blind test made them surer, though one trial isn't the rule's 16). **Ships** in revision 1.

**P6-GATE-4. Mono buses processed once.** Kind: performance. Priority: medium. Effort: S. **Bit-exact.** No approval. §3 e. Test: the mono-bus test renders identical; CPU on a mono bus about half.

*As built* (30 November 2026, every revision): on a mono bus whose detector hears the same on both channels (main, or a mono or missing sidechain), the detector filters, the mean squares, both crossovers, the expander and Upward run for the left only, and the right takes the left's values and state (cheap state, such as the machines, still runs). As MultiComp found, this is exact only while the right's state has stayed the left's: from a reset until the first block that isn't mono-able (a stereo sidechain chosen), where the crossovers' right channels take the left's state and both channels run from then on. Test: every settings set on a mono bus, and a mono bus whose detector goes to a stereo sidechain and back, against v1.7.4.

**P6-GATE-5. Skip the expander `pow` at 0 dB, and the off detector cuts.** Kind: performance. Priority: medium. Effort: S. **Bit-exact** (the cuts: while off; P6-CORE-8). §3 c, d. Test: legacy renders.

*As built* (30 November 2026): the expander's `pow` is skipped at exactly 0 dB (every revision). The cuts' part is P6-CORE-8, revision 1: a cut whose blend is exactly 0 doesn't run, and restarts from rest when its blend leaves 0. Test: Preview with Highpass from off to 1 kHz half-way: identical to v1.7.4 before, different after; Transient and the MIDI trigger at revision 1 render as v1.7.4.

*A/B step 1* (5 December 2026: FancyBench `revisions`, build of run 46702352700, on the user's eight clips; figures are the difference's worst 400 ms window against the signal, where step 1 of section 5's rule needs −60 dB or lower): CORE-8, Detector mode Transient, Highpass jumping 20 to 200 Hz every 2 s and 20 to 500 Hz every 0.5 s: **inaudible** on all sixteen renders (−335.9 dB or lower, rounding only). The improvement ships.

**P6-GATE-6. One crossover for audio and detector when they hear the same signal.** Kind: performance. Priority: low. Effort: S. **Changes output** (the detector hears compensated bands); old path kept. When the detector is Main L+R with no detector filters and no De-bleed, take the levels from the audio bands. Expected: about a third of the 1.63x Comp that three bands add. Test: band levels within 0.1 dB of today's on noise; open/close times within one sample on the drum test loop.

**P6-GATE-7. Compare levels in the linear domain.** Kind: performance. Priority: medium. Effort: M. **Bit-exact** with the bisection rule of §2 (to be proven by the legacy render tests; if MSVC's `log10` turns out not monotonic at some edge, fall back to the old path). No approval. Test: every legacy render of Gate identical; CPU at defaults.

*As built* (30 November 2026, every revision): `DetectorFilter` gives the mean square (`nextMeanSquare`) and its dB value (`toDb`) separately, the same arithmetic as `levelDb`. Each band's open and close thresholds become mean squares by bisection over the doubles (`GateDsp::smallestMeanSquareAt`), found again only when they move, and the machine compares mean squares (`Machine::stepOver`). dB values are computed only for the expander, Upward, De-bleed (whose threshold moves every sample), the MIDI trigger, and once per history column. Every render matches v1.7.4 to the bit on Windows and the Mac.

**P6-GATE-8. De-bleed from the complementary filter outputs.** Kind: quality. Priority: medium. Effort: S. **Changes output** with De-bleed on; old path kept. No parameter. Use the SVF's own low output (and, for Lowpass, its high output) for "outside", as §2 shows. Expected: a wanted tone at 1.2x the Highpass frequency no longer raises the threshold by 2.7 dB at 100 %. Test: the model's case, threshold raise < 0.3 dB.

**P6-GATE-9. Transient rise in the linear domain.** Kind: performance. Priority: low. Effort: S. Bit-exact or changes output, as §3 j. Test: transient-mode legacy renders.

*Not built* (30 November 2026): the rise is the difference of two `log10` values, which no single linear threshold reproduces to the bit, and as a sound change it isn't worth a revision for Transient's two `log10`.

**P6-GATE-10. Decay that follows the hit (adaptive decay).** Kind: feature. Priority: low. Effort: M. **Needs a parameter** (approval); default 0 keeps today's output. Oxford Drum Gate 2 scales decay by each hit's velocity [7]; ours has the velocity already (MIDI out, `GateDsp.cpp:846-863`). Release × (1 + amount × (velocity − 0.5)). Test: two hits 12 dB apart: release times differ by the set amount; amount 0 bit-identical.

**P6-GATE-11. Steeper detector filters (24 and 48 dB/oct).** Kind: feature. Priority: low. Effort: S. **Needs a parameter** (appended slope choice; approval); default 12 dB/oct keeps output. Pro-G goes to 48 dB/oct [12]; Soul DS already has 24/48 sections. Test: a hi-hat 2 octaves above a 100 Hz high-pass: 4x more rejection at 48 dB/oct; default bit-identical.

**P6-GATE-12. The output ceiling at true-peak settings.** Kind: correctness. Priority: medium. Covered by P6-CORE-6 (one change in `OutputCeiling`).

*As built* (1 December 2026, Gate's **revision 1**): with P6-CORE-6 (`docs/research/phase6/core.md`).

*Not in Gate's step 3* (30 November 2026): it is P6-CORE-6, one change in `OutputCeiling` for five plugins, which changes their latency with the ceiling on; to be done once, for all of them.

**P6-GATE-13. Small bit-exact clean-ups.** Kind: performance. Priority: low. Effort: S. **Bit-exact.** No approval. The history column length hoisted per block, the open amount's `cos` once per block, Pre-open's `lround` cached while settled (§3 g, h, i). Test: legacy renders and the history unit test identical.

*As built* (30 November 2026, every revision): the column length once per block, one `cos` per sample for the most open band (the curve never falls as the position rises), Pre-open rounded only when it moves. Test: as P6-GATE-1.

**P6-GATE-14. A shorter lookahead choice.** Kind: feature. Priority: low. Effort: S. **Needs a parameter** (a Lookahead length choice, appended; approval). Today Lookahead is a fixed 50 ms (`GateDsp.h:130`), five times Pro-G's and Ableton's 10 ms [4], [10]: a 10 ms choice covers drums with a fifth of the latency. Default 50 ms keeps old projects. Test: latency reported 480 samples at 48 kHz with 10 ms; Pre-open limited to it.

## 7. Sources

1. Bedroom Producers Blog, best free noise gates (GGate and others): https://bedroomproducersblog.com/2012/01/17/bpb-freeware-studio-best-free-noise-gate-vstau-plugins/
2. Production Expert, 7 best noise gate and de-noiser plugins for music in 2026: https://www.production-expert.com/production-expert-1/7-best-noise-gate-and-de-noiser-plugins-for-music-in-2026
3. Music Industry How To, best noise gate plugins 2026: https://www.musicindustryhowto.com/?p=1539727 ; Integraudio, best noise gate plugins: https://integraudio.com/10-best-noise-gate-plugins-vst-au-aax/
4. FabFilter Pro-G help (styles, Hold, lookahead): https://www.fabfilter.com/help/pro-g
5. Apple, Logic Pro effects guide (Noise Gate): https://support.apple.com/guide/logicpro/welcome/mac
6. FabFilter Pro-G manual (attack and lookahead advice): https://www.fabfilter.com/downloads/pdf/help/ffprog-manual.pdf
7. Sound On Sound, Sonnox Oxford Drum Gate 2 review: https://www.soundonsound.com/reviews/sonnox-oxford-drum-gate-2 ; Sonnox, "Oxford Drum Gate 2 is here": https://sonnox.com/articles/oxford-drum-gate-2-is-here/
8. sonible smart:gate: https://www.sonible.com/smartgate/
9. Steinberg Cubase plug-in reference (Noise Gate): https://www.steinberg.help/
10. Ableton Live audio effect reference (Gate): https://www.ableton.com/en/manual/live-audio-effect-reference/
11. Kilohearts Gate: https://kilohearts.com/products/gate
12. FabFilter Pro-G help, sidechain filters: https://www.fabfilter.com/help/pro-g
13. Noise gate (hysteresis, hold): https://en.wikipedia.org/wiki/Noise_gate
14. JUCE `dsp::NoiseGate`: https://docs.juce.com/master/classjuce_1_1dsp_1_1NoiseGate.html
15. Faust libraries, gates (`gate_mono`, `gate_gain_mono`): https://faustlibraries.grame.fr/libs/misceffects/ and https://faustlibraries.grame.fr/libs/compressors/
16. D. Giannoulis, M. Massberg, J. D. Reiss, "Digital Dynamic Range Compressor Design: A Tutorial and Analysis", JAES 60(6), 2012: https://www.eecs.qmul.ac.uk/~josh/documents/2012/GiannoulisMassbergReiss-dynamicrangecompression-JAES2012.pdf
17. J. P. Bello et al., "A tutorial on onset detection in music signals", IEEE TSAP 13(5), 2005: https://ieeexplore.ieee.org/document/1495485
