# Soul Delay: Phase 6 DSP review

Scope: `plugins/delay/src/DelayDsp.cpp`, `DelayDsp.h`, `DelayProcessor.cpp`, and the shared parts the delay uses (`fancy-core/include/fancy/dsp/DelayTime.h`, `PitchShifter.h`, `Smoother.h`, `Svf.h`, `OutputCeiling`). The design note is `docs/delay.md`. CPU figures come from `docs/measurements/delay.txt`, `delay-q23.txt` and the Wave 3 "As built" section of `docs/delay.md`.

## 1. What ours does

Each block, in signal order, for each of up to 16 taps (`delay::maxTaps`, `DelayTime.h:11`). Each tap has its own stereo ring and its own feedback loop.

| # | Block | Where | Cost, latency |
|---|---|---|---|
| 1 | Parameter read, once per block: every tap's 28 atomics plus the globals, then `setTargets` | `DelayProcessor.cpp:338-402`, `DelayDsp.cpp:286-466` | Negligible. Note mode is `noteMs`, which rounds to whole samples (`DelayDsp.cpp:353`) |
| 2 | Host transport: BPM (clamped 20 to 999), PPQ, playing | `DelayProcessor.cpp:404-422` | Read once per block |
| 3 | Smoothers: about 27 one-pole `Smoother::next()` calls per tap per sample, 20 to 30 ms. A smoother that has settled costs one compare | `DelayDsp.cpp:622-662`, `Smoother.h:110-121` | Paid every sample, even when settled |
| 4 | Filter coefficients: SVF `tan` and `exp2` recomputed every sample while a cutoff moves, never once settled | `DelayDsp.cpp:603-613`, `Svf.h:144-152` | `tan` + `exp2` per moving filter per sample |
| 5 | Modulation (wow and flutter): a rotating sine phasor renormalised each sample, plus an LCG random walk; optional rounded triangle (a `cos` only in the 10 % of the cycle at the corners) | `DelayDsp.cpp:685-769` | About 1/6 of Q2.3's added cost (+0.49 % on 4 taps) |
| 6 | Read heads: whole-sample read when nothing is modulated; 4-point Hermite (Catmull-Rom) when Motion or tape glide is active. Time changes either crossfade two heads linearly over 30 ms, or glide one head with a one-pole (150 ms time constant) | `DelayDsp.cpp:479-516`, `773-838` | 0 latency |
| 7 | Pitch shifter on the read (Wave 3): two-head grain shifter with a 4th-order SVF input low-pass and a WSOLA-style match per grain; the read moves 1248 samples (26 ms at 48 kHz) sooner to keep the tap time | `DelayDsp.cpp:782-861`, `PitchShifter.h:107-348` | +0.6 % (Mac) to +1.3 % (Windows) for four taps at +12 st |
| 8 | Lowpass / Highpass: 12 dB/oct TPT SVF, Q 0.707, crossfaded in and out | `DelayDsp.cpp:873-881` | 2 SVF ticks per channel when on |
| 9 | Resolution (bit crush): `round(x * 2^(bits-1))` | `DelayDsp.cpp:883-884` | One `round` per channel |
| 10 | Character: Tape (`u/sqrt(1+u^2)` soft clip, 90 Hz bell, one-pole HF loss); BBD (2 SVF low-passes at a clock-based cutoff, LCG noise scaled by an envelope) | `DelayDsp.cpp:518-585` | +0.95 % for 4 taps (2 Tape, 2 BBD) |
| 11 | Shaping: safety curve above 0.9 (tanh knee) and optional Saturate `tanh`, on the output and on the loop separately | `DelayDsp.cpp:26-41`, `889-892` | Four `tanh` a sample per tap with Saturate on |
| 12 | DC blocker in the loop: 5 Hz one-pole high-pass | `DelayDsp.cpp:894-896` | Cheap |
| 13 | Diffusion: four Schroeder all-passes in series in the loop (7.3, 11.9, 17.1, 23.7 ms; right channel × 1.07), g up to 0.65 | `DelayDsp.cpp:587-601`, `898-901` | +0.26 % for 4 taps |
| 14 | Freeze: loop writes back what it read, input gated, 30 ms crossfade | `DelayDsp.cpp:904-909`, `1058-1065` | Free while off |
| 15 | Reverse head: one backwards head per tap with a 5 ms raised-cosine fade at each window edge; its own LP, HP and crush | `DelayDsp.cpp:915-953` | +0.07 to +0.43 % for 4 taps |
| 16 | Write: input × gate + loop, ping-pong cross, safety curve when Feedback > 0, `isfinite` and a 1e-15 flush, float ring | `DelayDsp.cpp:957-1010` | |
| 17 | Width (M/S), pan (balance law), volume, sum into a double wet buffer | `DelayDsp.cpp:1014-1020` | |
| 18 | Tap sleep: an inactive tap sleeps after a whole ring of silence | `DelayDsp.cpp:1023-1036` | Active taps never sleep |
| 19 | Ducking: peak of max(|L|,|R|), 1 ms attack, Release one-pole; dB gain computer every 8 samples (`log10`, `pow`) with a linear ramp between | `DelayDsp.cpp:1075-1097` | +0.03 % |
| 20 | Wet, Dry, Output, soft bypass (10 ms) | `DelayDsp.cpp:1098-1109` | |
| 21 | Output ceiling (shared true-peak limiter), only when on; latency reported | `DelayProcessor.cpp:470-475` | Latency only while on |

Totals measured (`docs/measurements/delay.txt`): 1 plain tap 0.23 %, 4 plain taps 1.08 %, 16 plain taps 3.01 %, and 4 taps with everything on 3.11 %. The bench gives 0.40 × Soul Comp at the defaults (`docs/measurements/bench.txt:19`). Memory: 16 taps × 2 channels × a power-of-two ring of more than 10 s, allocated in `prepare` (`DelayDsp.cpp:159-170`). That is 67 MB at 48 kHz, 134 MB at 96 kHz, 268 MB at 192 kHz and **537 MB at 384 kHz**, whether or not a tap is used. Latency is 0, or the ceiling's while it is on. `getTailLengthSeconds` returns 10 s (`DelayProcessor.h:22`).

## 2. Usual and best methods

| Block | Ours | Usual method | Best known method | Verdict | Source |
|---|---|---|---|---|---|
| Static delay read | Whole samples, no interpolation | Whole samples, or linear | Whole samples (no colouring) for a static, tempo-synced time | best | JUCE `dsp::DelayLine` docs; KVR [a] |
| Modulated read | 4-point Hermite (Catmull-Rom) | Linear (cheap, dulls highs and moves the dulling with the fraction); 3rd-order Lagrange | 4-point Hermite/Lagrange un-oversampled; 6-point for the best quality; all-pass only for fixed fractions | best for cost | Niemitalo [b]; Dattorro [c]; KVR [a][d] |
| Time change, smooth | Two heads, linear 30 ms crossfade | Crossfade between two heads | Equal-power or linear crossfade; Timeless 3 also offers a time-stretched "Stretch" read | fine | Timeless 3 help [e] |
| Time change, tape | One-pole glide of the read position, 150 ms, no slew limit, no anti-alias filter | Slewed or low-passed read position | Rate-limited glide (bounded pitch excursion) plus a band limit while the head reads faster than 1 sample a sample | should change | [a][f]; our numbers below |
| Feedback limiting | Clamp at 100 % (110 % with Saturate), tanh-knee safety curve on the write | Hard clamp, or tanh in the loop | Soft saturator in the loop that lets feedback pass 100 % (Valhalla and Timeless go to 200 %) | fine | Valhalla [g]; Timeless [e] |
| Loop saturation | `tanh` (or a Padé tanh), not oversampled, no ADAA | Plain `tanh` | ADAA (first order) or 2× oversampling; in a loop, aliasing recirculates on each repeat | should change (low) | Parker et al. [h] |
| Tape saturation | `u/sqrt(1+u^2)`, drive 1 to 3, no ADAA | Soft clip | Same curve with ADAA, which `fancy-core` already has (`Saturation.h:31-42`, `Adaa` at `:202`) | should change; the note says "with ADAA" (`docs/delay.md:139`) but the code doesn't use it | [h] |
| Filters in the loop | TPT SVF, coefficients per sample while moving | RBJ biquads, or one-poles | TPT SVF (modulation-stable) | best | Zavalishin [i] |
| DC in the loop | 5 Hz one-pole HPF | Same | Same | best | [c] |
| Denormals | `ScopedNoDenormals` (`DelayProcessor.cpp:449`), 1e-15 flush on the write, `isfinite` guard | FTZ/DAZ | Same | best | JUCE |
| Tempo sync | Host BPM per block; whole-sample time; the crossfade follows tempo changes | Same | Same; delay time can also follow the host's PPQ (n.a. for a delay) | best | |
| Ping-pong | Mono input into one side, loops crossed | Same | Same, or a continuous cross amount (Timeless "Cross Feedback Mix") | fine (cross amount dropped by the user, `docs/delay.md:229-235`) | [e] |
| Ducking detector | Peak, 1 ms attack, one-pole release, gain in dB every 8 samples | Envelope follower on the input (Timeless: envelope follower modulating Wet) | Same, with hold or a smoothed threshold | fine | [e]; Valhalla 1.5.2 [j] |
| Wow/flutter | One sine (or rounded triangle) at Rate, plus a random walk | One LFO | Separate wow (0.5 to 3 Hz) and flutter (5 to 15 Hz plus random) components, at rates that scale with tape speed or delay time (Valhalla Tape) | fine; missing flutter | Valhalla [g]; Chowdhury [k] |
| BBD | 4th-order low-pass at `0.4 × 4096 / delay`, envelope-scaled noise, no compander, no clock aliasing | Low-pass tied to the clock, compander, noise | Raffel & Smith: anti-alias and reconstruction filters around a sampled line at the clock rate, compander, clock leakage | fine (stylised); the clock is 2× too fast | Raffel & Smith [l] |
| Reverse | One head per window, 5 ms raised-cosine fade at both edges | Two overlapping reversed grains crossfaded, or one with fades | Two overlapping heads with equal-power crossfades: no 10 ms dip at the window edge | fine | Model in `docs/delay.md:340-350` |
| Pitch in the loop | Two-head grain shifter with a pre-shift low-pass and a correlation match | Plain two-head shifter (Timeless; minimum delay 45 ms) | Ours (WSOLA-style alignment) is beyond the usual; PSOLA or phase-vocoder shifters add latency | best | Timeless [e2] |
| Diffusion | Four fixed-length all-passes in the loop | Same | Same, with a Size that follows the delay time (Valhalla DIFF Size) | fine | [g] |
| Memory layout | One ring per tap per channel, 16 taps always allocated | Same | Allocate only the taps in use, off the audio thread; interleave L/R | should change (memory) | below |

**Tape glide.** `glidePosition += (target - glidePosition) × 1.39e-4` a sample at 48 kHz (`DelayDsp.cpp:831-837`, `165`). A 375 to 500 ms change moves the head at first by 0.83 samples a sample, so the repeats drop almost three octaves. A 10 s to 100 ms change starts at 66 samples a sample. Shortening the delay plays the line faster than real time, with only Hermite between samples: everything above Nyquist ÷ speed folds back. Hardware tape can't go that fast (the motor has a bounded slew), and tape-style delays usually cap the speed. Proposal P6-DELAY-5: cap the head's speed (for example to between 0.25 and 4, two octaves) and band-limit the read while it runs fast, as `PitchShifter` already does before a rising shift (`PitchShifter.h:112-119`). This changes the output only while the time moves in tape mode.

**Saturation without ADAA.** Saturate is `tanh` on the output and on the loop (`DelayDsp.cpp:891-892`). Tape is `softCurve` at drive up to 3 (`:561-562`). Neither is oversampled nor anti-aliased. In a feedback loop, each repeat passes through the curve again, so its aliases recirculate and, with Filters inside the loop on, are only partly removed. The shared `fancy::dsp::Adaa` (`Saturation.h:199-230`) already has these curves with antiderivatives. The design note promises ADAA for Tape (`docs/delay.md:139`), but the as-built note doesn't say it was dropped. This is low priority: the curves are gentle and the levels are usually below the knee.

**BBD clock.** A BBD of N stages delays by N ÷ (2 f_clock) (Raffel & Smith [l]), so a 4096-stage line at delay d clocks at 2048 ÷ d, and its Nyquist is 1024 ÷ d. Ours sets the clock at 4096 ÷ d and the cutoff at 0.4 of that, 1638 ÷ d (`DelayDsp.cpp:521-522`). At 500 ms that gives 3.3 kHz, where a real 4096-stage chip's Nyquist is 2.0 kHz (and its filters sit below it). Ours is 1.6 times brighter than the chip it is named after. The note says "original models, not a recreation" (`docs/delay.md:141`), so this is a choice, not a bug. Worth fixing only with a listening check (P6-DELAY-9).

**Memory.** All 16 taps' rings are allocated and zeroed in `prepare` and zeroed again in `reset` (`DelayDsp.cpp:169-170`, `235-236`), even with one tap in use. At 384 kHz that is 537 MB a single instance. The usual approach is the same (fixed buffers). The better one is to size or allocate only the rings of taps in use, on the message thread, and hand them to the audio thread through a lock-free swap. A tap would wake only once its ring is ready (P6-DELAY-4).

## 3. Performance

| Hot spot | Where | Estimated gain | Bit-exact? |
|---|---|---|---|
| Loop shaping computed twice when it is the same value: with Filters inside the loop on (the default), `looped = read + (value − read) × 1` usually equals `value`, yet `shape()` runs on both. Reuse the output's result when `looped == value` exactly | `DelayDsp.cpp:889-892` | Halves the `tanh` calls with Saturate on (the note's worst case: "four times a sample per tap", `docs/delay.md:102`); about −0.3 % on 4 saturated taps | **Bit-exact** (same input, same deterministic function) |
| A settled fast path for a plain tap: at each 256-sample chunk, if every smoother is settled and Motion, Character, Diffusion, Pitch, Reverse and Freeze are off, run a loop that skips about 27 `next()` calls, the modulation, reverse, shifter and diffusion branches and the per-sample `reverseWindowFor` bookkeeping | `DelayDsp.cpp:620-1021` | Inferred 1.5 to 2× on plain taps (16 plain taps cost 3.0 %, 4.7 × Comp) | Bit-exact if the arithmetic keeps its order (a legacy-render test proves it) |
| `reverseWindowFor` runs at every window start with two `lround`s, even with Reverse off; `reverseDelay`, `sinceJump` and `reverseK` advance every sample | `DelayDsp.cpp:915-953` | Small | Bit-exact if skipped only while `reverseMix` is settled at 0 and resumed by `restartReverse` |
| Active taps never sleep: a tap that is on but has had no input for a ring's length still runs the full path | `DelayDsp.cpp:1026` | Large when the transport stops with many taps on | Bit-exact only if the woken state matches (the filter and DC states must decay to exact zero first); changes output otherwise |
| Rings are two separate arrays per tap; each read touches two cache lines | `DelayDsp.h:101` | Small (reads are sequential and prefetched); larger with 16 modulated taps | Bit-exact |
| Ducking: `log10` and `pow` every 8 samples | `DelayDsp.cpp:1083-1085` | Negligible (+0.03 %) | n.a. |
| Pitch shifter's match: one burst of about 9000 reads at each grain start (every 20 ms at ±12 st) | `PitchShifter.h:299-344` | Spikes inside one block; Windows +2.66 × Comp for four +12 st taps (`docs/delay.md:440`) | Spreading it out changes output |
| Character's `updateCharacter` divides and compares every sample while on | `DelayDsp.cpp:518-532`, `670-674` | Small | Bit-exact if moved to block rate (`targetDelay` and `characterAmount` change only per block) |
| Double precision throughout the per-sample path; float rings | whole file | Doubles are needed for the loop's accumulations; no change proposed | n.a. |
| No SIMD: the two channels are processed in scalar `for (ch)` loops | `:869-902` | A 2-wide L/R vectorisation could cut 30 to 40 % of the arithmetic (inferred) | Bit-exact if each lane does the same operations (SSE2 doubles are IEEE) |
| Memory: 537 MB at 384 kHz, all zeroed in `reset` | `:159-170`, `:235-236` | Memory, plus the time `reset` takes | Bit-exact |

## 4. The leaders

Why these count as most used: they head the 2025-26 best-of lists and user polls. EchoBoy, Timeless 3, Galaxy Tape Echo and Valhalla Delay are the top four in [m]. Hyperbits calls EchoBoy "the best delay plugin on the market" [n]. In KVR's "What's your fav delay" thread, users name EchoBoy, then Valhalla Delay and Timeless [o]. Stock: Ableton Echo and Logic's Stereo Delay ship with the two most used DAWs. The earlier market report (`docs/research/2026-11-market-report-detailed.md:225-260`) covered EchoBoy, Timeless and Valhalla Delay against Phase 2. Since then Q2.3, Wave 1, Wave 2 and Wave 3 have filled most of the gaps it listed (character, modulation, diffusion, groove, ducking, pitch, reverse). **That report says "Valhalla Delay has no dynamics control, so no ducking" (`:237`). That is out of date: Valhalla Delay 1.5.2 added ducking [j].**

### Paid

| Plugin | What sets it apart | How (documented / inferred) | Ours |
|---|---|---|---|
| **Soundtoys EchoBoy** | About 30 echo styles; Style Editor with Diffusion, Wobble, Saturation; Rhythm mode with 16 taps; Groove, Feel, Accent; Prime Numbers | Manual [p]: styles set the saturation, filtering and wobble; Prime Numbers nudges times to prime sample counts to avoid stacked combs (documented in name and section, mechanism inferred) | Taps, swing, diffusion, wobble: **equal**. Style presets as named models: **worse** (three Characters). Accent (alternating level on the beat): **missing** |
| **FabFilter Timeless 3** | Feedback to 200 % with saturation; feedback pan, cross mix and polarity invert; Tape or **Stretch** time-change read; pitch in the loop (minimum time 45 ms); envelope follower and XLFO modulation | Help pages [e][e2] | Stretch read (time stretching when the time moves): **missing**. Feedback invert: **missing**. Feedback over 110 %: **worse** (ours caps at 110 %). Pitch: **better** (ours aligns grains and keeps the tap time at 26 ms; theirs raises the minimum to 45 ms) |
| **Valhalla Delay** | Modes (Tape, HiFi, BBD, Digital, Ghost, Pitch, RevPitch), Era; separate **Wow and Flutter**, at rates that are "a factor of the delay time"; Drive with level compensation; Age (asperity, BBD compander noise); Diffusion Size relative to the delay; feedback to 200 %; ducking | Valhalla's control docs [g]; v1.5.2 [j] | Flutter as its own fast component: **missing** (ours has one rate plus random). Diffusion Size: **missing** (fixed lengths). Drive with gain compensation: **worse** (Amount only). Frequency shifter (Ghost): **missing** |
| **UAD Galaxy Tape Echo** | Space Echo model: multi-head combinations, spring reverb, tape-speed pitch glide | UA product page (documented); circuit-level model (inferred) | Multi-head combinations: **equal** in effect (taps with shared Note mode). Tape glide: **worse**, no speed cap (section 2) |
| **Waves H-Delay** | Simple analog-style delay with LoFi, ping-pong, modulation, tempo | Waves product page | **Better** than ours on nothing measurable; ours covers it |

### Free

| Plugin | Why it counts | What sets it apart | Ours |
|---|---|---|---|
| **Valhalla Freq Echo** | Long-standing free plugin from Valhalla, often listed with Supermassive | Frequency shifter in the feedback loop (barber-pole echoes) | Frequency shift in the loop: **missing** (pitch shift is there) |
| **Valhalla Supermassive** | Free; on most 2025 lists of free delays and reverbs [m] | Feedback delay networks between delay and reverb | Diffusion covers a little: **worse** for washes |
| **Ableton Echo** (stock) | Ships with Live | Two delay lines, Character (Noise, Wobble), Reverb, **Ducking** and **Gate** in the loop; "Repitch / Fade / Jump" time-change modes | Fade (our crossfade) and Repitch (our glide): **equal**. Jump: n.a. Gate: **missing** |
| **Logic Stereo Delay / Tape Delay** (stock) | Ships with Logic | Tape Delay: flutter rate and intensity, "Freeze" | **Equal** |

## 5. Common mistakes

| Mistake | Why it matters | Ours | Source |
|---|---|---|---|
| Changing the delay time with no interpolation or crossfade | Clicks | OK: crossfade or glide (`DelayDsp.cpp:773-838`) | KVR "Parameter smoothing for delay line?" [q] |
| Linear interpolation on modulated reads | Dulls the highs in a way that moves with the fraction, and aliases | OK: Hermite (`:103-110`) | KVR [a][r]; Niemitalo [b] |
| All-pass interpolation on a fast-moving delay | Transients from the all-pass state when the fraction jumps | n.a. | Dattorro [c]; KVR [d] |
| **LFO parameters not smoothed** | Rate and Random steps move the read position at once, so it clicks | **MISTAKE** `DelayDsp.cpp:290-291` (Rate and Random set raw), `:691-696`. Amplitude = (2^(c/1200) − 1) ÷ (2π Rate) × fs. At 12 cents, Rate 0.80 → 0.81 Hz (one automation step) moves the read centre by 0.8 samples, and the offset by up to 1.6; at 50 cents, 0.10 → 0.11 Hz jumps 203 samples. Random 0.3 → 0.4 moves the offset by 0.1 × amplitude (6.6 samples at 12 cents, 0.8 Hz) | §4.2 of `CLAUDE.md`; [q] |
| Other parameters not smoothed | Zipper noise on automation | **MISTAKE (minor)**: Character Amount is set raw (`:292`) and steps Tape's drive, bell and loss and BBD's cutoff once per block (`:531-550`); Duck threshold is set raw (`:455`), so a step moves the gain in 8 samples (`:1085`) | §4.2 |
| Reading faster than real time without band-limiting | Aliasing during pitch-up glides | **MISTAKE (quality)**: tape glide up to 66 samples a sample (section 2, `:831-837`) | [a]; PitchShifter's own pre-filter (`PitchShifter.h:112-119`) shows the fix |
| Unbounded feedback, NaN and runaway | Blows up the bus | OK: clamp, safety curve, `isfinite` (`:16`, `:976-1004`), output ceiling | |
| DC build-up in the loop | Offset grows with each pass | OK: 5 Hz blocker (`:894-896`) | [c] |
| Denormals in the decaying tail | CPU spikes | OK: `ScopedNoDenormals`, 1e-15 flush (`:1000-1004`) | JUCE forum |
| Non-linearity in the loop without anti-aliasing | Aliases recirculate | **MISTAKE (low)**: `:891-892`, `:561-562`; the note claims ADAA for Tape (`docs/delay.md:139`) | Parker et al. [h] |
| Modulo `%` on the ring index | Cost and negative-index bugs | OK: power-of-two mask (`:160-161`) | |
| Reading the sample being written | Off-by-one at the minimum delay | OK: reads happen before the write; Hermite never goes closer than 2 (`:494`, `:508`) | |
| Tail length shorter than the effect | Hosts that suspend silent plugins cut the repeats | **Minor**: 10 s (`DelayProcessor.h:22`), but Feedback 100 to 110 % and Freeze ring forever. JUCE allows `std::numeric_limits<double>::infinity()` | JUCE `getTailLengthSeconds` docs |
| Tempo of 0 or missing from the host | Divide by zero | OK: keeps the last, clamps 20 to 999 (`DelayProcessor.cpp:410-414`) | |
| Delay time rounded too coarsely for sync | Flams against the grid | OK: ±0.5 sample | |
| Allocating in `process` | Glitches | OK | |
| Huge fixed allocations | Memory at high rates | **Mistake (memory)**: 537 MB at 384 kHz (`:159-170`) | |
| Reverse window with a single head | A gap at each window edge | OK by design: 5 ms fades, −0.05 dB (`docs/delay.md:340-350`) | |

## 6. Proposed Phase 6 items

**P6-DELAY-1. Smooth Mod rate and Random, and keep the read centre continuous.** Kind: correctness. Priority: **high**. Effort: S. **Changes output** while Rate or Random move (old path by `stateVersion`); a project with these held still renders the same. No approval needed. Smooth `modRate` (in log Hz) and `modRandom` over 30 ms like Depth, so `modAmplitude` (`DelayDsp.cpp:691-696`) glides. Expected gain: no clicks when Rate is automated or turned (0.8 to 203 samples of jump today). Test: a 1 kHz tone, Depth 12 cents, Rate ramped 0.8 → 2 Hz by automation in 64-sample steps; the largest sample-to-sample step stays under the tone's own (the existing click test).

*As built* (1 December 2026, Delay's **revision 1**, `DelayDsp::latestDspRevision`): Mod rate glides in log Hz and Random linearly, over 30 ms, as Depth does; each lands exactly on the value asked for (the rate takes the asked-for value, not exp of its log, when the glide settles), so still settings render as v1.7.4. A sleeping tap snaps to them when it wakes. Model `docs/research/phase6/delay-model.py`: Rate 0.8 to 1.75 Hz at Depth 12 cents, the largest output step 15.1 times a 1 kHz tone's own at revision 0, 1.07 times at revision 1; Random 0 to 1 at 30 cents, 10.8 and 1.20 times. Test: `tests/DelayP6Tests.cpp` checks those cases (revision 0 over 5 times, revision 1 under 1.12 and 1.3 times), and six settings sets at revision 1 with still settings render as v1.7.4.

*A/B step 1* (5 December 2026: FancyBench `revisions`, build of run 46702352700, on the user's eight clips; figures are the difference's worst 400 ms window against the signal, where step 1 of section 5's rule needs −60 dB or lower): Tap 1 Feedback 40 %, Mod depth 12, Mod rate gliding 0.8 to 4 Hz over 4 s and Random 0 to 100 over 3 s: **may be heard** on all eight; whole clip −8.8 to −31.0 dB, worst window −23.9 to +1.1 dB. The figures overstate it: once the modulation's phase differs, the two renders drift apart in time and the difference nears the signal's own level. ABX decides. Steps 2 and 3 (`difference.wav`, then ABX) are the user's.

*A/B steps 2 and 3* (6 December 2026, the user, Lacinato ABX, `old.wav` against `new-matched.wav`, 16 trials, 12 or more right = heard): the break: 7/16 (p = 0.77), **not heard**, so the improvement ships. The drift step 1 measured isn't heard.

**P6-DELAY-2. Share the loop's shaping when it equals the output's.** Kind: performance. Priority: **high**. Effort: S. **Bit-exact.** No approval. Expected: halves the `tanh` calls with Saturate on and Filters in the loop (the default), the note's named worst case. Test: legacy render bit-identical with Saturate on and off, both curves; CPU §0.4 for 4 saturated taps.

*As built* (1 December 2026, every revision): when the loop's input is the output's value (Filters inside the loop at 100 %), with the same sign of zero, the loop takes the output's shaped value instead of shaping again. Test: six settings sets (Saturate on with Filters in and out of the loop, the fast tanh, Tape and BBD, reverse and pitch, diffusion, ping-pong), still and with Mod rate, Random, Amount, Duck's threshold and Saturate moving, against a frozen v1.7.4 copy (`tests/LegacyDelayV174Dsp.*`): identical. CPU (`delay p6 cpu`, run 46568724860 (Windows) and 46564865704 (the Mac runner), four saturated taps): Windows 1.218 % to 1.065 % (−13 %), the Mac runner 1.035 % to 0.894 % (−14 %).

**P6-DELAY-3. A settled fast path for plain taps.** Kind: performance. Priority: medium. Effort: M. **Bit-exact** (same operations in the same order). No approval. Expected: inferred 1.5 to 2× on plain taps; 16 plain taps from 3.0 % toward 1.5 to 2 %. Test: random-block legacy renders of every preset, bit-identical; CPU §0.4 at 1, 4 and 16 plain taps.

*As built* (1 December 2026, every revision): at each chunk, a tap whose smoothers are all settled, with Motion, Character, Diffusion, Pitch, Reverse and Freeze off (and nothing of them left to clear) and no crossfade or glide under way, runs `DelayDsp::processPlainTap`: the same arithmetic in the same order, without the per-sample `next()` calls, modulation, shifter and diffusion branches. The reverse head's bookkeeping still advances, so Reverse switched on later starts where it would have. Filters, resolution, saturation and ping-pong stay on the fast path. Test: `tests/DelayP6Tests.cpp`, every factory preset's settings plus two plain taps, features switched on and off during playback, blocks of 1 to 700 samples, against v1.7.4 at revisions 0 and 1: identical. CPU (`delay p6 cpu`, run 46609509655), v1.7.4 to today, Windows / the Mac runner: 1 plain tap 0.269 to 0.155 % (−42 %) / 0.235 to 0.130 % (−45 %); 4 plain taps 0.907 to 0.449 % (−51 %) / 0.654 to 0.311 % (−53 %); 16 plain taps 3.458 to 1.635 % (−53 %) / 2.802 to 1.076 % (−62 %); four saturated taps, with P6-DELAY-2, 1.556 to 0.807 % (−48 %) / 1.218 to 0.625 % (−49 %).

**P6-DELAY-4. Allocate rings only for taps in use.** Kind: performance (memory). Priority: medium. Effort: M. **Bit-exact.** No approval. Allocate a tap's ring on the message thread when `used` goes on and pass it in through a lock-free swap; the tap stays asleep until its ring arrives. Expected: one tap at 48 kHz from 67 MB to 4 MB; one at 384 kHz from 537 MB to 34 MB. Test: memory after load with 1 and 16 taps; adding a tap during playback is click-free and allocates nothing on the audio thread (allocation-hook test).

*As built* (1 December 2026, every revision, bit-exact): a tap has its ring (left and right, 10 s each) only while it's used. Rings are made off the audio thread: in `prepareAudio`, after a state or preset loads (`stateApplied`), on Add tap, and by a keeper thread every 30 ms for automation; in an offline render inline at each block, so the result never depends on thread timing. A tap wakes only once its ring exists; a sleeping, unused tap hands its ring back (an atomic state: none, ready, returned) and the keeper frees it. A sleeping tap's ring is silent, so a fresh zeroed one plays the same. `DelayDsp` on its own (tests, tools) still makes every ring in `prepare`. Not the lock-free swap the review proposed: the audio thread only reads the state, and a tap simply sleeps a block or more longer when its ring isn't there yet. Test: `tests/DelayP6Tests.cpp`, 26 s in random blocks with a tap added, removed until it sleeps and gives its ring back, and added again: identical to rings made up front, with 1/16 of the memory at one tap (about 4 MB a tap at 48 kHz, 67 MB for all 16); a tap without its ring stays asleep, then wakes; the plug-in holds one tap's rings, two after Add tap. Green in 46669289687 (Windows) and 46702352700 (both).

*Left for a later session* (rings handed to the audio thread through a lock-free swap; its own push).

**P6-DELAY-5. Cap the tape glide's speed and band-limit fast reads.** Kind: quality. Priority: medium. Effort: M. **Changes output** while a tape-mode time moves. No approval (no new parameter). Limit the head's speed to between 0.25 and 4 (two octaves) and low-pass the read at 0.45 × rate ÷ speed while speed > 1, reusing the SVF pair in `PitchShifter`. Expected: no folded aliases on time sweeps. Test: 10 s → 100 ms in tape mode on a 5 kHz tone; no partial below 4 kHz above −80 dB; pitch never beyond ±2 octaves.

*Step 5* (it changes the sound).

**P6-DELAY-6. Smooth Character Amount and Duck threshold.** Kind: correctness. Priority: medium. Effort: S. **Changes output** only while they move. No approval. Test: the click test with Amount and Threshold automated in steps.

*As built* (1 December 2026, Delay's **revision 1**): Character Amount glides over 30 ms (its filters and curve follow it per sample while it moves) and Duck's threshold over 30 ms; each lands exactly on its value. Test: Tape's Amount 0 to 1 at once steps the output no more than the tone itself does (run 46564865704: 0.0650 against the tone's 0.0654; revision 0 jumps to the darker setting, 0.0592); Duck's threshold 0 to -40 dB on a steady -6 dBFS tone: 2 ms after the change revision 1 hasn't ducked yet while revision 0 has, and 0.3 s later they agree within 1e-3 of the level.

*A/B step 1* (5 December 2026: FancyBench `revisions`, build of run 46702352700, on the user's eight clips; figures are the difference's worst 400 ms window against the signal, where step 1 of section 5's rule needs −60 dB or lower): Character Tape with Amount gliding 0 to 100 over 4 s: **may be heard** on all eight, worst window −44.7 to −56.6 dB (whole clip −55.2 to −59.6). Duck amount 100 with Duck threshold jumping 0 to −40 dB every 2 s: all eight, whole clip −17.4 to −26.6 dB, worst window −14.5 to +2.4 dB: the step and the 30 ms glide duck the echoes at slightly different moments, which a difference can't tell from the click removed. ABX decides. Steps 2 and 3 (`difference.wav`, then ABX) are the user's.

*A/B steps 2 and 3* (6 December 2026, the user, Lacinato ABX, `old.wav` against `new-matched.wav`, 16 trials, 12 or more right = heard): Duck threshold on the A#m loop: 7/16 (p = 0.77); Amount on the lead: 6/16 (p = 0.89). Both **not heard**, so the improvement ships.

**P6-DELAY-7. ADAA on Tape's curve and on Saturate.** Kind: quality. Priority: low. Effort: S. **Changes output** (old path kept). No approval. Use `fancy::dsp::Adaa` with the existing `softCurve` and tanh antiderivatives (`Saturation.h`). Also fixes the note's claim. Test: Tape 100 %, 60 % feedback, 7 kHz tone at −3 dBFS; aliased partials 15 dB lower than today; CPU within +0.1 % per tap.

*Step 5* (it changes the sound).

**P6-DELAY-8. Separate flutter, and wow that follows the delay time.** Kind: feature. Priority: low. Effort: M. Changes output only when used. **Needs approval (parameter).** A per-tap Flutter amount (5 to 15 Hz plus random, as Valhalla's Tape mode and Chowdhury's measured spectra have) beside today's Rate. Test: flutter's spectrum peak between 5 and 15 Hz; Flutter 0 bit-exact.

*Deferred to step 6* (parameter).

**P6-DELAY-9. BBD clock at the chip's rate.** Kind: quality. Priority: low. Effort: S. **Changes output** for BBD taps (old path kept). No approval. Use 2048 ÷ d for the clock (or a "stages" constant of 2048), so the band limit tracks a 4096-stage chip. Test: the BBD test's cutoff at 500 ms falls from 3.3 to about 2 kHz; listening check first.

*Step 5* (it changes BBD's sound).

**P6-DELAY-10. Infinite tail while it can ring forever.** Kind: correctness. Priority: low. Effort: S. **Bit-exact** for audio. No approval. Return infinity from `getTailLengthSeconds` when Freeze is on or any tap's Feedback is ≥ 100 %, else 10 s (the host reads it outside the audio thread; flag it with an atomic). Test: host harness reads the tail in both states.

*As built* (1 December 2026, every revision, no change to the audio): the decision was infinity on VST3 and a 60 s tail on AU (user, 1 December 2026), through `FancyProcessor::unendingTailSeconds`. JUCE 8.0.17's VST3 wrapper reports infinity as `kInfiniteTail`; its AU wrapper hands the number to the host as it is, and what Logic or `auval` make of infinity isn't documented. The tail is unending while Freeze is on or a used tap's Feedback is 100 % or more, else 10 s as before. Test: `tests/DelayP6Tests.cpp`, the processor made as VST3 and as AU.

**P6-DELAY-11. Feedback polarity and a "Stretch" time change.** Kind: feature. Priority: low. Effort: M (polarity S, Stretch L). Changes output only when used. **Needs approval (parameter).** Polarity per tap (Timeless's Feedback Invert); Stretch reuses `PitchShifter` to hold pitch while the time moves. Test: polarity bit-exact when off; Stretch keeps a 1 kHz tone within 5 cents during a 375 → 500 ms change.

*Deferred to step 6* (parameter).

**P6-DELAY-12. L/R-interleaved rings and a 2-wide channel loop.** Kind: performance. Priority: low. Effort: M. **Bit-exact** if each lane performs the same IEEE operations. No approval. Test: legacy renders bit-identical; CPU §0.4 at 16 modulated taps.

*As built* (1 December 2026, every revision, bit-exact): each tap's ring holds both channels interleaved (left at 2n, right at 2n + 1), so reading both lands in the same cache lines. The 2-wide loop isn't built: each lane would still run `std::tanh` and the filters one at a time, leaving only the ring reads to pair, which the interleaving already does. Test: the legacy renders against v1.7.4, identical. CPU (`delay p6 cpu`, 16 modulated taps at Depth 10 cents, v1.7.4 to today): Windows 2.997 to 3.010 % (+0 %, run 46669289687) and 4.233 to 4.415 % (+4 %, run 46702352700), the Mac runner 4.144 to 3.390 % (−18 %, 46702352700). No gain on Windows, within the runner's noise; a gain on the Mac runner.

*Left for a later session* (bit-exact, its own push).

## 7. Sources

- [a] KVR, "Algorithms for modulated delay": https://www.kvraudio.com/forum/viewtopic.php?t=486842 ; JUCE `dsp::DelayLine` interpolation types: https://docs.juce.com/master/classjuce_1_1dsp_1_1DelayLine.html
- [b] O. Niemitalo, "Polynomial interpolators for high-quality resampling of oversampled audio": http://yehar.com/blog/wp-content/uploads/2009/08/deip.pdf
- [c] J. Dattorro, "Effect Design Part 2: Delay-Line Modulation and Chorus", JAES 1997: https://ccrma.stanford.edu/~dattorro/EffectDesignPart2.pdf
- [d] KVR, "Allpass Interpolation": https://www.kvraudio.com/forum/viewtopic.php?t=353366 ; "Allpass interpolation latency": https://www.kvraudio.com/forum/viewtopic.php?t=470481
- [e] FabFilter Timeless 3 help, Delay controls: https://www.fabfilter.com/help/timeless/using/delaycontrols ; [e2] FX controls (pitch, 45 ms minimum): https://www.fabfilter.com/help/timeless/using/effects ; manual PDF: https://www.fabfilter.com/downloads/pdf/help/fftimeless3-manual.pdf
- [f] KVR, "Why does linear interpolation produce aliasing?": https://www.kvraudio.com/forum/viewtopic.php?t=548568
- [g] Valhalla DSP, "ValhallaDelay: The Controls": https://valhalladsp.com/2019/04/16/valhalladelay-the-controls/ ; "The MODE Control": https://valhalladsp.com/2019/04/16/valhalladelay-the-mode-control/
- [h] J. Parker, V. Zavalishin, E. Le Bivic, "Reducing the aliasing of nonlinear waveshaping using continuous-time convolution", DAFx-16: https://www.dafx.de/paper-archive/2016/dafxpapers/20-DAFx-16_paper_41-PN.pdf
- [i] V. Zavalishin, "The Art of VA Filter Design": https://www.native-instruments.com/fileadmin/ni_media/downloads/pdf/VAFilterDesign_2.1.0.pdf
- [j] Synth Anatomy, "ValhallaDelay 1.5.2 adds three new modes with ducking": https://synthanatomy.com/2019/11/valhalladelay-v-1-5-2-adds-three-delay-modes-with-ducking.html
- [k] J. Chowdhury, "Real-time Physical Modelling for Analog Tape Machines", DAFx-19: https://www.dafx.de/paper-archive/2019/DAFx2019_paper_3.pdf
- [l] C. Raffel, J. Smith, "Practical Modeling of Bucket-Brigade Device Circuits", DAFx-10: https://colinraffel.com/publications/dafx2010practical.pdf
- [m] Blue Turtle Audio, "Top 10 Delay VST Plugins in 2025" (leaders only): https://blueturtleaudio.com/blogs/news/top-10-delay-vst-plugins-in-2025 ; Unison: https://unison.audio/best-delay-plugins/ ; Puremix: https://www.puremix.com/blog/best-creative-delay-plugin-in-2026
- [n] Hyperbits, "Top 20 Best Delay Plugins": https://hyperbits.com/blog/best-delay-plugins/
- [o] KVR Effects forum, "What's your fav delay and why?": https://www.kvraudio.com/forum/viewtopic.php?t=635668
- [p] Soundtoys EchoBoy manual: https://www.soundtoys.com/wp-content/uploads/EchoBoy-Manual.pdf ; product page: https://www.soundtoys.com/product/echoboy/
- [q] KVR, "Parameter smoothing for delay line?": https://www.kvraudio.com/forum/viewtopic.php?t=412600&start=30
- [r] KVR, "modulated allpass filter": https://www.kvraudio.com/forum/viewtopic.php?t=533127
- Earlier research: `docs/research/2026-11-market-report-detailed.md` (section 7), `docs/enhancements.md` (section 6), `docs/delay.md`.
