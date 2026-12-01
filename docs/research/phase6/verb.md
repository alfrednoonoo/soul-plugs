# Soul Verb: Phase 6 DSP review

Reviewed 29 November 2026 against the code at `cf10048`. Every claim about our code was read in the file cited. CPU figures are from `docs/measurements/verb.txt`, `docs/measurements/verb-q28.txt` and `docs/verb.md` (Wave 3 "As built"): Verb plain with a 3 s IR in Zero latency is 1.62 to 1.81 x Soul Comp at its defaults (runs 45863329197 and 45885824732).

## 1. What ours does

Signal order on the audio thread (`plugins/verb/src/VerbDsp.cpp`, `processChunk`, lines 199-447):

| # | Block | Where | Cost / latency |
|---|---|---|---|
| 1 | NaN guard and dry delay ring (latency compensation), sidechain ring delayed the same | `VerbDsp.cpp:252-284` | trivial; per-sample `%` indexing |
| 2 | Pre-delay: ring, smoothed delay (40 ms), linear interpolation only while moving, whole samples once settled | `VerbDsp.cpp:286-305` | trivial |
| 3 | Shimmer feedback added to the convolver input, Freeze input mute (20 ms) | `VerbDsp.cpp:307-323`, `VerbW3.cpp:272-304` | only while on |
| 4 | Convolver: non-uniform partitioned, stereo packed as `L + iR` in one complex FFT per stage | `Convolver.cpp` | see below; 0 or 4096 samples latency |
| 4a | Direct FIR, 128 taps per path, per-sample SSE dot product on a doubled history | `Convolver.cpp:397-416`, `ConvolverKernels.h:56-66` | 256 MACs/sample stereo (512 true stereo); Zero latency only |
| 4b | Audio-thread stages N = 128 (3 partitions) and 512 (7) | `Convolver.cpp:26-28`, `transform` 118-190 | one 2N complex FFT forward and inverse per block |
| 4c | Worker stages N = 2048, 8192, 32768 (Low CPU: 2048, 8192, 32768 from IR 0) on one thread per convolver, deadline-ordered, taken over by the audio thread if not started, 200 us spin if running | `Convolver.cpp:29-38`, `418-479`, `524-553` | worker 1.0-1.4 % of a core for a 4 s IR (`verb.txt`) |
| 4d | Frequency-domain delay line per stage, complex multiply-accumulate in SSE (`addsub`) | `Convolver.cpp:152-169`, `ConvolverKernels.h:68-90` | 2 CMACs per bin per partition (4 for true stereo) |
| 4e | Modulate: two tail convolvers crossfaded at equal power by a drifting LFO | `Convolver.cpp:350-395` | 1.85 x (Zero latency) and 2.04 x (Low CPU) the plain convolver (`verb-q28.txt`); 6 `sin`/`cos` per sample |
| 5 | IR swap: new convolver (built on the build thread with its own worker) crossfaded with the old one at equal power over 64 ms | `VerbDsp.cpp:163-197`, `354-365` | two convolvers run for 64 ms |
| 6 | Shimmer loop: 200 Hz high-pass, shared `PitchShifter` (plain mode), loop gain `0.9/sqrt(E)`, RMS guard; convolver called in pieces of at most the loop delay | `VerbW3.cpp:229-325`, `VerbDsp.cpp:454-462` | +0.36 to 0.40 x Comp (Windows) |
| 7 | Freeze: 400 ms history ring always written; capture = 8 Hann frames x 2 channels of real FFT; resynthesis one complex inverse per hop with a shared random phase step | `VerbW3.cpp:12-225` | +0.38 x Comp (Windows, `ComplexFft`) |
| 8 | Center/Width (mid-side), Wet, Ducking and Gate (`fancy::dsp::WetDucker`, `WetGate`) on the delayed input or sidechain, Dry, Output, bypass, mode-switch mute | `VerbDsp.cpp:401-436`, `fancy-core/include/fancy/dsp/WetDynamics.h` | ducker: `log10` + `pow` per sample while on |

Off the audio thread: the IR builder (`IrBuilder.cpp`, generators, LP/HP, EQ, Decay STFT, Trim, Stretch, resampler, Modulate's decorrelation) runs on `BuildThread` (`VerbProcessor.cpp:421-433`). It costs no playing CPU.

Latency: 0 (Zero latency) or 4096 samples (Low CPU) at every rate (`Convolver.h:23-24`), reported with `setLatencySamples` (`VerbProcessor.cpp:467`).

## 2. Usual and best methods

| Block | Ours | Usual method | Best known method | Verdict | Source |
|---|---|---|---|---|---|
| Zero-latency partitioning | Direct 128-tap FIR, then uniform stages of 128, 512 (audio thread), 2048, 8192, 32768 (worker), each starting at 2N for worker stages | Gardner's non-uniform scheme: direct FIR head plus doubling block sizes | Non-uniform with a few uniform-partition levels (Garcia, Wefers): fewer, larger levels, each a uniform FDL; background threads for the big levels | best (this is the Wefers/Battenberg design) | [1][2][3] |
| Stage FFT engine | `juce::dsp::FFT::perform`: vDSP on Mac, JUCE's scalar fallback on Windows | Vendor FFT (IPP, vDSP, FFTW, PFFFT) | A SIMD FFT; we already own one (`fancy::dsp::ComplexFft`, 4.4 x JUCE's at 4096 points on Windows) | **should change** (Windows) | `Convolver.h:97`, `ComplexFft.h:22-30` |
| Stereo packing | Two real channels in one complex FFT, separated with conjugate symmetry | Two real FFTs | Same cost either way; ours is fine | best | [2] |
| Frequency-domain delay line | Ring of partition spectra, CMAC loop over partitions | Same | Same, SIMD CMAC; AVX doubles width | fine | `Convolver.cpp:152-169` |
| Background scheduling | One worker per convolver at JUCE `highest`, deadline-first, audio thread takes over unstarted jobs | Worker threads at high priority | Real-time (time-constraint) threads joined to the host's audio workgroup on macOS; take-over for missed deadlines (ours has it) | fine; workgroup **should change** | [3][4] |
| IR change | New convolver with an empty FDL; output crossfade, equal power, 64 ms | Output crossfade between two convolvers | Keep the input history: crossfade in the DFT domain on a shared FDL (Wefers), or let the old convolver ring out on its own input while the new one takes new input (what Soul Room does for Quality) | **should change** | [5], `docs/room.md` decision 4 |
| Crossfade law | Equal power (sin/cos) | Equal power or linear | Linear (equal gain) for correlated signals, equal power only for uncorrelated ones | should change with the item above | [6] |
| Modulated convolution | Early part plus two decorrelated tails crossfaded by an LFO | Static IR | Fusion-IR: many captured IR snapshots of a modulated reverb, played in sequence (LiquidSonics) | fine (ours is the synthetic equivalent) | [7] |
| LFO | `cos` and `sin` per sample (6 calls) | Per-sample sin or table | Control-rate gains with linear interpolation, or a rotating phasor | should change | `Convolver.cpp:385-390` |
| Freeze | Spectral: RMS magnitude of 8 frames, random phase step shared by both channels | Loop of the last N ms, or infinite feedback in algorithmic reverbs | Spectral freeze is the right method for a convolver (no loop to hold); ours is modelled | best | `docs/verb.md` Wave 3 |
| Shimmer | Two-head granular shifter in a feedback loop through the convolver, anti-alias low-pass before rising shifts, loop guard | Granular (Eventide H910 style) shifter in the reverb's feedback | Same; phase-vocoder shifters are cleaner but cost more and smear transients | best | [8] |
| Ducker | Peak follower, dB-domain envelope, `log10` and `pow` per sample | Same | Gain computed at control rate, or in the log2 domain with fast approximations | fine (shared code: see `core.md`) | `WetDynamics.h:42,49,85` |

**Stage FFT engine.** `Convolver::Stage` uses `juce::dsp::FFT` (`Convolver.h:97`, `Convolver.cpp:50,82,128,188`). On Windows the build has no IPP, so this is JUCE's scalar fallback FFT, which takes a spin lock in `perform` and isn't vectorised [9]. The project already has `fancy::dsp::ComplexFft`, an SSE Stockham FFT that measured 4.4 times JUCE's at 4096 points on Windows and is JUCE (vDSP) on the Mac (`ComplexFft.h:22-35`). The convolver's FFTs are the largest single cost on the worker and a large part of the 128 and 512 stages on the audio thread, so this is the main efficiency item. On the Mac `ComplexFft` *is* `juce::dsp::FFT`, so the Mac output is unchanged; on Windows the rounding changes. One difference to handle: JUCE's inverse scales by 1/size, `ComplexFft`'s own engine doesn't (`ComplexFft.h:29-31`), so the stage must scale (fold the factor into the IR spectra at build time, which is free).

**IR change.** `acceptIncoming` makes the new convolver active with empty delay lines and fades the old one out with `cos` over 64 ms (`VerbDsp.cpp:193-196`, `354-365`). Everything the old convolver still had to play from earlier input is gone after 64 ms: turning any module knob while a long reverb is sounding cuts its tail, then the tail of new input builds up again. Room avoided exactly this for its Quality switch (decision 4 A, "the tail never drops out"). Two better methods:
- **Ring-out (as Room):** the old convolver stops taking input (a 5-10 ms input fade) and keeps playing until its output stays under -90 dB for 100 ms, or for a cap such as 3 s then a 50 ms fade. The new convolver takes the input from the swap. No output crossfade is needed, so the equal-power bump also goes. Cost: two convolutions for up to the cap. A third swap while one is ringing fades the ringing one over 20 ms (Room drops it at once, which clicks: see `room.md`).
- **Shared FDL (Wefers [5]):** the input spectra don't depend on the IR, so a new convolver with the same partition layout could adopt the old one's frequency-domain delay lines and crossfade in the DFT domain with no extra CPU. It needs the two convolvers' block phases aligned and the worker jobs quiesced, which our one-worker-per-convolver design makes awkward. Ring-out is the practical choice.

**Crossfade law.** The old and new IRs are usually near copies (a knob moved a little), so their outputs are correlated and the equal-power law gives up to +3 dB at the midpoint [6]. With ring-out there is no output crossfade at all.

## 3. Performance

| Hot spot | path:line | Estimated gain | Output |
|---|---|---|---|
| JUCE fallback FFT in every stage on Windows | `Convolver.cpp:50,82,128,188` | `ComplexFft` is 4.4 x faster at 4096 points; FFTs are most of the worker's 1.0-1.4 % and part of the audio thread's 0.6 %; estimate 30-45 % of Verb's Windows CPU (inferred, to be measured with §0.4) | changes output on Windows only; Mac bit-exact |
| Integer modulo per bin in the spectrum split: `(n - k) % n` | `Convolver.cpp:90,136` | Only k = 0 needs it; a few % of `transform` | bit-exact |
| Input copied into every stage's buffer and every stage's output summed separately, per sample | `Convolver.cpp:500-517` | One shared input block per chunk; small (5 stages x 2 copies per sample) | bit-exact if the summation order is kept |
| Direct FIR as one horizontal dot product per output sample | `Convolver.cpp:397-416` | Block form (outer product over output samples) with AVX: about 2 x on the 128-tap part; the audio thread's share is 0.07-0.64 % | changes output (summation order) |
| Modulate LFO: `cos` x 2, `cos(left)`, `sin(left)`, `cos(right)`, `sin(right)` per sample | `Convolver.cpp:385-390` | Gains at a 16-sample knot with linear interpolation, or a phasor: removes 6 transcendental calls per sample (about 0.05-0.1 % of a core) | changes output |
| Freeze capture: 16 real FFTs (JUCE fallback on Windows) in one block when Freeze turns on | `VerbW3.cpp:121-144` | Pack L + iR into one `ComplexFft` per frame (8 instead of 16, each SIMD): removes a spike of roughly 0.5-1 ms at 48 kHz (estimate) | changes output on Windows |
| Freeze resynthesis moves the whole accumulator each hop (`std::copy` of size - hop) | `VerbW3.cpp:217-221` | Ring buffer; small | bit-exact |
| Per-sample `%` on the dry, key and pre-delay rings | `VerbDsp.cpp:261-263`, `278-280`, `297-298` | Power-of-two rings with masks, or wrap tests; small | bit-exact |
| One worker thread per convolver: a modulated IR has three (early part, tail A, tail B), six during a swap | `Convolver.cpp:269-273`, `VerbProcessor.cpp:398-400` | One worker per instance serving all stages by deadline: fewer threads, fewer wake-ups | bit-exact (offline waits for every job) |
| Final partition 32768 samples at every rate | `Convolver.cpp:30-31,37` | A 60 s IR at 384 kHz has about 700 partitions of 32768: roughly 1400 CMACs per output sample and several GB/s of memory traffic. A last level of 131072 or 262144 above 96 kHz (start at 2N) would cut it 4-8 x. Typical IRs (2-5 s at 48 kHz) have 3-4 such partitions, so no gain there | changes output |
| Ducker and gate in the dB domain per sample | `WetDynamics.h:42,49,85` | Shared code, covered in `core.md` | changes output |

No denormal risk on the audio thread (`ScopedNoDenormals` at `VerbProcessor.cpp:503`). The worker thread is a different story (section 5). Work for disabled features is already skipped: silent stages (`Convolver.cpp:207-251`), Ducking and Gate (`VerbDsp.cpp:246-247`), the loop and Freeze (`VerbDsp.cpp:233-243`). Double precision in the output mix (`VerbDsp.cpp:364-436`) is a handful of operations per sample and harmless.

## 4. The leaders

Verb is a convolution reverb with an IR builder, plus Freeze, Shimmer, Ducking and a gate. Its category's leaders are convolution and hybrid reverbs. Usage evidence: Altiverb is called the industry standard and Reverberate/Seventh Heaven lead convolution roundups [10][11][12]; Space Designer and Hybrid Reverb ship with the two most-used DAWs that have one. There are no polls of free convolution reverbs; the free ones below are named in roundups only.

| Leader | Why it counts | What sets it apart | How (documented / inferred) | Ours |
|---|---|---|---|---|
| Audio Ease Altiverb 8 (paid) | "The original convolution reverb", standard in post [10][11] | Library of real spaces, true stereo and 5.0 IRs, stage positioner (source placement in the room) | Documented: IR sets measured from several positions; the positioner switches between them [10] | Library: ours is 32 generated IRs, no measured spaces (**worse**, by design: no third-party audio). True stereo: **equal**. Positioner: **missing**; Center/Width only pan the wet |
| LiquidSonics Seventh Heaven / Reverberate 3 (paid) | Most-praised modulated convolution [12][13] | Fusion-IR: a modulated hardware reverb (Bricasti M7) captured as many IRs and played in sequence, so the tail moves like the hardware | Documented in outline: "many individual impulse responses ... like a movie is a series of frames" [13]; the exact interpolation is not published | Modulate crossfades two synthetic tails: **equal in idea, simpler** (two states, not many). Fine for its purpose |
| Logic Space Designer (stock) | Logic's convolution reverb | Synthesized IR mode with volume, filter and density envelopes [14] | Documented [14] | Reverb generator with Density, Build-up, Attack, Decay module, EQ module: **equal or better** (more shaping modules); no drawn envelopes |
| Ableton Hybrid Reverb (stock, Live Suite) | Live's flagship reverb | Convolution and algorithmic engines in series or parallel, Freeze, Shimmer algorithm, Low Mult [15] | Documented [15] | Freeze and Shimmer: **equal**. Hybrid convolution plus algorithm: **missing** inside Verb (the suite has Room as a separate plugin) |
| MeldaProduction MConvolutionEZ (free) | Named in convolution roundups [11] | Simple file convolver | Inferred from product page | **Better**: zero latency, true stereo, builder |

Live behaviour on IR changes: none of these vendors documents how a swap sounds. Ours cuts the tail on every change (section 2), which a user hears whenever a module is tweaked during playback. Fixing it matters more than any missing feature, because the rack invites live tweaking.

## 5. Common mistakes

| Mistake | Why it matters | Ours | Source |
|---|---|---|---|
| Heap allocation in the audio thread through an FFT library's scratch space | Allocation can block | **MISTAKE** `VerbW3.cpp:129`: on Windows JUCE's fallback `performRealOnlyForwardTransform` allocates a `HeapBlock` when `16 + size x 8` bytes reach 256 kB, which is size 32768: Freeze's frame size at 352.8 and 384 kHz (`VerbW3.cpp:15-20`). The convolver itself uses `perform` (no scratch): OK | [9] |
| Worker threads without FTZ/DAZ | MXCSR is per thread: denormal products in the FDL run up to 100 x slower, and a job's result depends on which thread ran it | **MISTAKE** `Convolver.cpp:544-553`: `Worker::run` sets no `ScopedNoDenormals`, while the audio thread's take-over path (`Convolver.cpp:424-430`) runs under FTZ/DAZ (`VerbProcessor.cpp:503`). In an offline render whether a job is taken over depends on timing, so outputs that reach the denormal range (about -760 dB) aren't strictly repeatable | [3] |
| Tail cut on IR change | Audible drop of the reverb on every edit | **MISTAKE** `VerbDsp.cpp:193-196`: new convolver starts empty, old faded in 64 ms | [5] |
| Equal-power crossfade of correlated signals | +3 dB bump | **MISTAKE** `VerbDsp.cpp:358-365` (minor; goes with the item above) | [6] |
| Reporting a finite tail while frozen | Hosts that suspend silent plugins (Cubase's "suspend VST3 processing", REAPER's silence auto-bypass) cut the frozen pad | **MISTAKE** `VerbProcessor.cpp:528-534`: ignores Freeze. Soul Room returns infinity while frozen (`RoomProcessor.cpp:259-260`) | JUCE VST3 wrapper maps infinity to `kInfiniteTail` |
| Unreported or wrong latency | Misaligned dry/wet, phase issues | OK: 0 or 4096 at every rate, tested (`verb.txt`) | [1] |
| Lock in the audio path | Priority inversion | OK in effect: JUCE's `perform` spin lock is per FFT object and each stage is run by one thread at a time (`docs/verb.md`) | [9] |
| Worker below audio priority, not real-time | Late blocks under load; on Apple silicon a non-workgroup thread can land on efficiency cores | Partly: `highest` priority (`Convolver.cpp:272`), take-over and a late counter cover misses; no audio workgroup on the Mac | [4] |
| Partition sizes that depend on the sample rate or block size | Latency that changes between loads | OK: sizes in samples, any block size (`docs/verb.md` §5.3) | [1] |
| Sample-rate mismatch between IR and session | Pitch and length shift | OK: windowed-sinc resampler, tested (`verb.txt`) | |
| IR level jumps between IRs | Loudness surprises | OK: library normalised, Equal loudness option | |
| Shimmer runaway or aliasing in the loop | Feedback blow-up, folded partials | OK: loop gain from E, guard, anti-alias low-pass in the shifter (`docs/verb.md` Wave 3, tests 4-7) | [8] |
| Single-precision error growth in long FFT convolution | Noise floor rises | OK: tested against direct convolution, worst sample error under 0.02 relative (`verb.txt`) | [2] |
| Spikes from all audio-thread stages finishing in the same callback | Worst-case block time | OK in practice: worst block 97 us of 2667 us (`verb.txt`) | [3] |

## 6. Proposed Phase 6 items

**P6-VERB-1. Convolver FFT on `fancy::dsp::ComplexFft`.** Kind: performance. Priority: high. Effort: M. Changes output on Windows (rounding); Mac bit-exact (`ComplexFft` is JUCE's vDSP there). Old path kept for projects saved before it (`stateVersion`). No approval needed. Expected gain: 30-45 % of Verb's Windows CPU (estimate; the worker's FFT share). Fold JUCE's 1/size inverse scale into the IR spectra. Test: the existing convolver-against-direct-convolution test at block sizes 1 to 8192 in both modes and true stereo; legacy test renders old projects bit-identical through the old engine; §0.4 CPU ratio before and after.

*Step 4*, with CORE-3.

**P6-VERB-2. Keep the tail on an IR swap (ring-out).** Kind: quality. Priority: high. Effort: M. Changes output only while an IR is swapped during playback; module settings aren't automatable and an offline render waits for the build before it starts (`VerbProcessor.cpp:514-516`), so saved renders don't contain a swap; still keep the old crossfade behind `stateVersion` to be safe. No approval needed. Gain: no reverb drop and no +3 dB bump on edits; costs a second convolution for up to the cap. Test: a sustained note into a 3 s hall, change LP/HP at 1 s: the 200 ms RMS after the swap stays within 1 dB of a render that had the new IR all along (a new IR) or of the old one (same IR rebuilt); a third swap during ring-out shows no step above -60 dB.

*Step 5* (it changes the sound during swaps).

**P6-VERB-3. FTZ/DAZ on the convolver worker.** Kind: correctness. Priority: high. Effort: S (one `juce::ScopedNoDenormals` at the top of `Worker::run`). Changes output only where values reach the denormal range; makes offline renders independent of which thread ran a job. No approval. Test: feed 1e-36-level input for 10 s and check worker time stays flat; render twice with forced take-overs and compare bit for bit.

*As built* (1 December 2026, every project): `juce::ScopedNoDenormals` at the top of the convolver's `Worker::run`, so a job gives the same result whichever thread runs it. Values in the denormal range become 0, as they already did when the audio thread took a job over. Test: the existing Verb legacy renders, identical.

**P6-VERB-4. Infinite tail while frozen.** Kind: correctness. Priority: medium. Effort: S. Bit-exact (no audio change). No approval. Test: `getTailLengthSeconds()` returns infinity with Freeze on, the IR tail otherwise; host harness: frozen pad keeps sounding after input stops with silence suspension on.

*As built* (1 December 2026, every revision, no change to the audio): infinity on VST3 and a 60 s tail on AU (user, 1 December 2026), through `FancyProcessor::unendingTailSeconds`, as P6-DELAY-10. Frozen, the tail is unending; otherwise the IR's length as before. Soul Room's Freeze, which returned infinity on every format since Wave 3, uses the same helper. Test: `tests/VerbW3Tests.cpp`, as VST3 and as AU.

**P6-VERB-5. Freeze capture without allocation and with half the FFTs.** Kind: correctness and performance. Priority: medium. Effort: S. Pack L + iR into one `ComplexFft` per frame (8 transforms instead of 16), no JUCE real-only call on the audio thread. Changes output on Windows (Freeze is automatable, so keep the old capture for old projects). No approval. Test: an allocation-trap run at 384 kHz with Freeze toggled; capture spectrum within 0.01 dB of the old; worst block time at Freeze-on halves.

*Step 5* (it changes the sound).

**P6-VERB-6. Real-time worker on macOS and one worker per instance.** Kind: performance and robustness. Priority: medium. Effort: M. Join the host's audio workgroup (`juce::AudioWorkgroup`, `audioWorkgroupContextChanged`) with a real-time thread, and serve every convolver of the instance (active, outgoing, Modulate's tails) from one deadline-ordered worker. Bit-exact (offline renders already wait). No approval. Test: the CPU test's late-block and take-over counters at 64-sample blocks on the Mac runner; thread count stays 1 per instance.

*As built* (1 December 2026, every project, bit-exact), the one-worker half: `verb::ConvolverWorker`, one thread for all of a Verb instance's convolvers (the one playing, the one fading out, Modulate's tails: up to six threads before), runs the waiting block due soonest (the smallest) first. Convolvers join it when built and leave when freed, off the audio thread; leaving waits for a block of theirs being run. A convolver built without one (tests, tools) starts its own. Not built: the real-time thread in the host's audio workgroup on macOS. The worker's large blocks run over many audio cycles, which doesn't fit a workgroup's per-cycle deadline, and no CI host provides a workgroup to measure it with; left for a decision. Test: `tests/VerbTests.cpp`, own and shared workers render to the bit in both modes, with and without Modulate, in random blocks; convolvers join and leave. Measured (`verb p6 worker measurement`, Modulate, 3 s IR, 64-sample blocks paced at real time, a worker per convolver against one shared): no late blocks and no jobs taken over either way on both runners; the audio thread's share Windows 2.47 to 2.41 %, the Mac runner 2.74 to 2.20 %; the worst block Windows 303 to 419 µs, the Mac runner 1886 to 383 µs of 1333 (run 46702352700). Green in 46669289687 (Windows) and 46702352700 (both).

*Left for a later session* (threading; its own push).

**P6-VERB-7. Modulate's LFO at control rate.** Kind: performance. Priority: medium. Effort: S. Compute the two crossfade gains per channel every 16 samples on the absolute sample grid and interpolate linearly (as Room does). Changes output (old path kept). No approval. Gain: 6 transcendental calls per sample removed. Test: the existing Modulate tests (sidebands under -60 dB beyond ±2 Hz, repeatability); Depth 0 unchanged.

*Step 5* (it changes the sound).

**P6-VERB-8. Bit-exact tidy-ups.** Kind: performance. Priority: low. Effort: S. `(n - k) % n` per bin (`Convolver.cpp:90,136`), shared stage input (`Convolver.cpp:500-517`), mask-indexed rings (`VerbDsp.cpp:261-298`), ring accumulator in `SpectralFreeze` (`VerbW3.cpp:217-221`). Bit-exact. No approval. Test: the legacy convolver test and every Verb legacy render bit-identical; §0.4 CPU.

*As built* (1 December 2026, every project), in part: the spectrum split's `(n - k) % n` is `k == 0 ? 0 : n - k`; the dry, key and pre-delay rings wrap with one comparison (`wrapUp`, `wrapDown`). Left for later: the shared stage input and Freeze's ring accumulator. Test: every Verb legacy render, identical. *The rest* (1 December 2026): Freeze's accumulator is a ring (its size is a power of two) whose start moves by a hop, where it shifted the whole accumulator down every hop; each slot gets the same additions in the same order. Test: a frozen copy of v1.7.4's `VerbW3` (`tests/LegacyVerbW3V174.*`), three captures, the later ones with the ring part-way round, at 44.1 to 192 kHz: every sample identical. Green in 46702352700. The shared stage input isn't built: each stage hands its block to the worker by swapping buffers, so one shared input would need a copy per block in place of those swaps.

**P6-VERB-9. Larger last partition at high rates.** Kind: performance. Priority: low. Effort: M. Above 96 kHz (or when a stage would hold more than about 64 partitions), add a 131072 or 262144 level starting at 2N. Changes output (old path kept). No approval. Gain: 4-8 x less FDL work for long IRs at 192-384 kHz. Test: direct-convolution accuracy test with a 20 s IR at 384 kHz; latency still 0/4096.

*Step 5* (it changes rounding).

**P6-VERB-10. Block-form direct FIR.** Kind: performance. Priority: low. Effort: M. Changes output. Gain: about half of the 128-tap head's cost; small in absolute terms. Test: accuracy test; CPU.

*Step 5* (it changes rounding).

**P6-VERB-11. Source position in the IR (Altiverb's positioner, simplified).** Kind: feature. Priority: low. Effort: L. Needs approval (parameter, layout). A generator option (Early pattern from a chosen source position in the image-source box) rather than a live control. Test: first-reflection times match the image-source model per position.

*Deferred to step 6* (parameter and layout).

Not proposed: the partitioning itself (already the best-known scheme), the stereo packing, spectral Freeze and the granular shimmer, which match or beat the usual methods.

## 7. Sources

1. W. G. Gardner, "Efficient Convolution without Input-Output Delay", JAES 43(3), 1995. https://www.aes.org/e-lib/browse.cfm?elib=7987
2. F. Wefers, *Partitioned convolution algorithms for real-time auralization*, PhD thesis, RWTH Aachen, 2015. https://publications.rwth-aachen.de/record/466561/files/466561.pdf
3. E. Battenberg, R. Avizienis, "Implementing Real-Time Partitioned Convolution Algorithms on Conventional Operating Systems", DAFx 2011. https://ericbattenberg.com/pdf/partconvDAFx2011.pdf
4. Apple, "Adding Parallel Real-Time Threads to Audio Workgroups". https://developer.apple.com/documentation/audiotoolbox/workgroup_management/adding_parallel_real-time_threads_to_audio_workgroups ; JUCE `AudioWorkgroup`: https://docs.juce.com/master/classAudioWorkgroup.html
5. F. Wefers, M. Vorländer, "Efficient time-varying FIR filtering using crossfading implemented in the DFT domain", Forum Acusticum 2014. https://www.researchgate.net/publication/280979516_Efficient_time-varying_FIR_filtering_using_crossfading_implemented_in_the_DFT_domain
6. Equal-power vs equal-gain crossfades for correlated signals: J. O. Smith, *Spectral Audio Signal Processing*, overlap-add and crossfade discussion. https://ccrma.stanford.edu/~jos/sasp/
7. LiquidSonics, "Seventh Heaven: your questions answered". https://www.liquidsonics.com/2019/10/21/seventh-heaven-questions-and-answers/
8. Valhalla DSP, ValhallaShimmer notes (pitch shifting in a reverb feedback loop). https://www.valhalladsp.com/shimmer/ValhallaShimmerNotes.pdf
9. JUCE `juce_FFT.cpp` (fallback engine: spin lock in `perform`, `HeapBlock` scratch from 256 kB). https://github.com/juce-framework/JUCE/blob/master/modules/juce_dsp/frequency/juce_FFT.cpp
10. Audio Ease, Altiverb. https://www.audioease.com/altiverb/
11. `docs/research/2026-11-market-report-detailed.md`, section 6, and its sources [10]-[13].
12. MuseHub, "Best reverb plugins in 2026". https://www.musehub.com/learn/best-reverb-plugins
13. Production Expert, "7 reasons I love LiquidSonics Seventh Heaven". https://www.production-expert.com/production-expert-1/7-reasons-i-love-liquidsonics-seventh-heaven
14. Apple, Logic Pro User Guide, Space Designer density envelope. https://support.apple.com/en-kg/guide/logicpro/lgcef2af4784/10.7/mac/11.0
15. Ableton, Live 12 manual, Hybrid Reverb. https://www.ableton.com/en/manual/live-audio-effect-reference/
