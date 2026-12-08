# Phase 6 design note: `fancy-core`, the shared FFT and convolution path (P6-CORE-3)

**Status: recommendations approved (user, 8 December 2026); the layouts and the proposed drops await the user's yes** (`docs/phase6-design/README.md`). No code before it's approved.

Step 4 of `docs/phase6.md`. This note covers P6-CORE-3 and the items that `phase6.md` and your reviews put inside it:

| Item | Plugin | What | Where it was described |
|---|---|---|---|
| CORE-3 | `fancy-core` | the shared transforms and convolution engine | `research/phase6/core.md` §2, §3 h-i, §6 |
| FIR-1 | FIR | single-channel transforms on our FFT: no lock, no heap at 32768 | `research/phase6/fir.md` |
| FIR-2 | FIR | two channels per complex transform | same |
| FIR-3 | FIR | a frame's work spread over the hop from 1024 points (+N/8 latency, decision 5) | same |
| EQ-5 | EQ | linear phase on our FFT | `research/phase6/eq.md` |
| VERB-1 | Verb | the convolver on `ComplexFft` | `research/phase6/verb.md` |
| MULTICOMP-6 | MultiComp, DS | the last linear band from the delayed input | `research/phase6/multicomp.md` |
| MULTICOMP-7 | MultiComp, DS | linear phase: partition work spread over callbacks (moved here 30 November 2026) | same |
| MULTICOMP-8 | MultiComp, DS | linear phase on a real FFT | same |
| MULTICOMP-S2 | MultiComp, DS | the transition width scales with the crossover; empty partitions skipped (approved 8 December 2026, "with step 4") | `research/phase6/sound/multicomp.md` |

Proposed to add (decision D4): **VERB-5** (Freeze capture on one complex transform per frame, without JUCE's real-only FFT), approved for step 5 but with the same heap fault at 352.8 and 384 kHz.

Not in it: EQ-6 and EQ-10 (longer lengths and non-uniform partitions, step 6; the engine below leaves room for them), VERB-9 and VERB-10 (step 5), and the FFTs that run off the audio thread (the Analyzer, EQ Match, Verb's IR builder, Harmony's detector, which is already on `RealFft`).

## 1. What's wrong today

On Windows, JUCE has no vendor FFT (we don't use IPP), so `juce::dsp::FFT` is JUCE's scalar fallback. It takes a spin lock in `perform`. Its real-only transforms take their scratch space from `alloca` below 256 KB and **from the heap above that, at 32768 points and up**, on whatever thread calls them (`research/phase6/core.md` §2, checked on the pinned tag). Our own `ComplexFft` (Stockham radix-4, SSE) measured 4.4x faster than JUCE's fallback at 4096 (`docs/verb.md:689`).

| User | Transform today | Sizes on the audio thread | Fault |
|---|---|---|---|
| FIR (`StftFrames::analyse`, `synthesise`, `synthesiseUnwindowed`) | JUCE real-only | frames 256 to 32768, so FFTs to 65536 when convolving | heap at 32768 and up (breaks §4 rule 1); lock; scalar |
| MultiComp and DS (`LinearCrossover`) | JUCE real-only, FFT 1024 (x2 per doubling of the rate above 72 kHz) | 1024 to 4096 | lock; scalar; everything in the callback that crosses a partition boundary |
| EQ (`LinearPhase`) | JUCE real-only, FFT = 2 x length / 16 | 256 to 2048 (x rate) | lock; scalar |
| Verb (`Convolver::Stage`) | JUCE complex, L in the real part, R in the imaginary | 256 to 65536 | lock; scalar |
| Verb Freeze (`SpectralFreeze::capture`) | JUCE real-only, 4096 x rate | 4096 to 32768 | heap at 352.8 and 384 kHz |

On the Mac, JUCE's engine is vDSP, which is fast and allocation-free. The faults are Windows-only. The engine's structure (no distributed work, a complex multiply in interleaved scalar code, one convolution per band) costs on both.

## 2. Design

Three layers in `fancy-core`, each usable alone.

### 2.1 Transforms

**`ComplexFft` gains split-format entry points.** It keeps `perform` (interleaved, as today, used by EQ's spectral bands and Verb's Freeze) and adds:

```cpp
// re and im apart, as the engine holds them inside; no interleave or de-interleave pass.
void performSplit (const float* inRe, const float* inIm, float* outRe, float* outIm, bool inverse) noexcept;
```

On Windows this is the existing Stockham engine without its first and last pass (`research/phase6/core.md` §3 i: about 10 to 15 % of a transform). On the Mac it's vDSP's `vDSP_fft_zop` on a `DSPSplitComplex`, called directly: Accelerate is already linked through `juce_dsp`, so this isn't a new dependency. The own engine also takes orders 2 to 5 (a scalar radix-2 path), so no size falls back to JUCE's locked engine.

**`RealFft` gains the same.** `forwardSplit (const float* in, float* re, float* im)` gives bins 0 to N/2. `inverseSplit` takes them back. Both are unscaled. On the Mac they're `vDSP_fft_zrip`, whose native layout is split. Elsewhere they're the N/2 complex transform plus a vectorised packing step. `forward` and `inverse` (interleaved) stay as they are for Harmony.

**Scaling** is folded in where it's free: into the kernel spectra (convolvers) or the synthesis window (FIR), never as a pass of its own.

### 2.2 Spectral kernels

`fancy/dsp/SpectralMath.h`: split-complex helpers, SSE on x64, plain loops that clang vectorises for NEON on the Mac.

- `multiplyAccumulate (xRe, xIm, hRe, hIm, accRe, accIm, bins)`: acc += x · h.
- `multiply`, `scale`, `add`.

**Summation order is part of the contract.** Partitions are summed oldest-first into one accumulator per bin, with each product's real and imaginary parts formed as `xr*hr - xi*hi` and `xr*hi + xi*hr`. The SIMD lanes run across bins, never across partitions. FMA contraction is turned off for this file (`-ffp-contract=off` on clang, `/fp:precise` already on MSVC), so the Windows and Mac results differ only by their transforms. This makes MULTICOMP-7's distributed sums exact. They are the same products, summed in the same order, at earlier times.

### 2.3 `UniformConvolver`

`fancy/dsp/UniformConvolver.h`: a uniformly partitioned overlap-save convolver with a frequency-domain delay line. It's what `LinearCrossover` and EQ's `LinearPhase` each carry a copy of today, written once.

- **Inputs and kernels.** It has C input channels and K kernels, each kernel with its own number of partitions (MULTICOMP-S2: a short band's kernel uses fewer partitions, and the empty ones are never multiplied). An output is a sum of (input, kernel) pairs. That covers a crossover band (one input, one kernel), EQ's `same`, `leftRight` and `midSide` routings (one kernel each), and its `matrix` routing (two pairs per output).
- **Kernel slots.** There are four slots, handed over through an atomic index, as today. `design` writes a slot's partitions as split spectra with the 1/N inverse scale folded in. Hand-over happens at a partition boundary with the existing one-partition linear crossfade, so a design change sounds the same as it does today.
- **Distributed sums (MULTICOMP-7).** At a boundary, partition 0's product needs the newest input, but partitions 1 to P-1 only need inputs already in the delay line. The engine works those out during the callbacks *before* the boundary. It keeps one accumulator per output, does at most ceil((P-1)/B) partitions' products per callback (B = the number of callbacks a partition spans, measured from the host's block size and recomputed when it changes), and finishes any left over at the boundary. That's always correct, and only slower when the block size jumps up. At the boundary only the forward FFT per input, partition 0's products and the inverse FFT per output remain. EQ gets the same for free.
- **Forward FFTs once per input.** MultiComp today does one forward transform per channel and then one inverse per band, and DS likewise. That stays, but on split spectra.
- **The last band (MULTICOMP-6).** The crossover's last band becomes the input, delayed by the latency, minus the sum of the other bands. That's one convolution fewer per channel: 25 % of the work at 4 bands. It's exact in arithmetic, and the bands still sum to the delayed input, now to rounding by construction.
- **No allocation, lock or system call** after `prepare`. `prepare` takes the largest partition, channel count, kernel count and partitions per kernel, and allocates everything.

**`LinearCrossover` v2** is a new class (`LinearCrossover2`) on `UniformConvolver`: the same API, the same latency, the same Kaiser design, plus MULTICOMP-S2's per-band lengths. The partition is 512 at 48 kHz, and the latency stays `partition + (length - 1) / 2`, which S2 keeps (each shorter kernel is centred on the same delay). **EQ's `LinearPhase`** moves onto `UniformConvolver` in place, behind its revision (below).

### 2.4 `StftFrames` (FIR)

- `analyse`, `synthesise` and `synthesiseUnwindowed` take a `RealFft` path (FIR-1), chosen in `prepare` by a `Layout::engine` field. The interleaved bin layout that FIR's per-bin code reads is kept, so `SpectralEngine`'s masks are untouched. JUCE's 1/N inverse scale moves into the synthesis window.
- FIR's stereo and key paths call `analysePair` and `synthesisePair`, which already exist for EQ (FIR-2). That gives half the transforms.
- FIR-3: `Layout::extra = N/8` and six stages from 1024 points up, as already built for 8192 and up. The latency is N + N/8 (decision 5, approved).

### 2.5 Verb

- **VERB-1.** `Convolver::Stage` holds a `ComplexFft` in place of `juce::dsp::FFT`. It keeps its L-real/R-imaginary pairing and its non-uniform stages and worker. The FDL sums use `multiplyAccumulate` on split spectra (the stage's spectra are stored split). The 1/size inverse scale is folded into the IR spectra when the stage is built (on the builder thread).
- **VERB-5 (D4).** `SpectralFreeze::capture` analyses L and R as one complex transform per frame (8 transforms instead of 16), with no JUCE call left on the audio thread.

## 3. Old projects and the revisions

Every change here changes output by rounding (and FIR-3 by latency, MULTICOMP-S2 by design), so each plugin's new instances get a new DSP revision and saved projects keep today's code, frozen (P6-CORE-1).

| Plugin | Revision today | New instances | What the revision selects |
|---|---|---|---|
| FIR | 0 | 1 | `StftFrames`' engine; FIR-3's staging and latency |
| EQ | 0 | 1 | `LinearPhase`'s engine (minimum-phase and dynamic paths unchanged) |
| Verb | 0 | 1 | the convolver's transforms when a stage is built; Freeze's capture |
| MultiComp | 1 | 2 | `LinearCrossover` or `LinearCrossover2` |
| DS (and DS-Mini, which shares the engine) | 1 | 2 | the same, in Linear mode; DS's round-2 items (S1, S2) join revision 2 in their own note |

**The old engines stay as they are,** under their current names, so a revision-0 render runs today's code byte for byte. The plugins' legacy render tests prove it, as in step 3.

**Switching.** The revision is set only in `setStateInformation` (message thread), and `stateApplied()` sees it. Each plugin prepares the engine its revision needs. If a state load changes the revision after `prepareToPlay`, the processor re-prepares that engine inside `suspendProcessing`, as a sample-rate change does. A host that loads a project does this before playing, so nothing is heard. MultiComp and DS hold both crossovers prepared (a few hundred KB) to avoid the suspend. FIR and Verb rebuild, because their engines are large at 32768 points.

## 4. Decisions for you

- **D1. The Mac.** (a, recommended) One engine on both systems. On the Mac the new revision calls vDSP directly in split format. New Mac instances change by rounding too, under −120 dB, and old Mac projects are unchanged. (b) The Mac keeps today's engines for every revision. That's bit-exact everywhere on the Mac, but MULTICOMP-7 and S2 and FIR-2 and FIR-3 would then need a second copy of the work in the old engines, which this note avoids.
- **D2. Old engines frozen as they are** (recommended), rather than kept as a "slow mode" of the new classes. The legacy tests then prove revision 0 without any reasoning about rounding.
- **D3. Distributed sums for EQ too** (recommended). It costs nothing extra once the engine has it, and EQ's worst callback at 128 samples and length 16384 falls the same way as MultiComp's.
- **D4. VERB-5 pulled into step 4** (recommended), because it's the same heap fault, and its fix (one complex transform per frame) is the same change as its "half the FFTs".
- **D5. MULTICOMP-S2 in the same revision 2 as the speed-ups** (recommended). S2 is a sound change and goes through §5's A/B and ABX. If it's heard and not preferred, it's taken out of revision 2 before release (as HARMONY-4 was in v1.7.5), and the per-band lengths revert to today's 4095 without touching the engine.

## 5. Tests

- **Transforms** (`tests/ComplexFftTests.cpp`, extended): split against interleaved, to the bit on Windows; forward then inverse returns N times the input within 1e-6 relative at every order from 2 to 16; on the Mac, the split vDSP path against JUCE's vDSP within 1e-6.
- **Kernels:** `multiplyAccumulate` against a scalar double reference; and the distributed accumulator to the bit against an all-at-once sum, for every block size from 1 to 8192 and with block sizes changing during the render.
- **`UniformConvolver`:** against direct convolution in double, below −120 dB, at block sizes 1, 7, 128, 512, 4096 and 8192 and with variable sizes; kernel swaps mid-render with the crossfade, matching today's within −120 dB.
- **Each user**, new revision against today's output: FIR at every frame size and mode, EQ at every length and routing, Verb in both modes and true stereo, MultiComp and DS at 2 to 8 bands. All below −120 dB, except MULTICOMP-S2's own change and FIR-3's latency (aligned before comparing).
- **Old revisions:** every legacy render test unchanged, to the bit.
- **Allocation:** a counting `operator new` in the test binary around FIR's `process` at 32768, Verb's Freeze capture at 384 kHz, and every user's `process`: zero allocations.
- **MULTICOMP-7:** the largest single callback at 128 samples, measured by FancyBench's per-callback maximum, falls to about a third, with renders identical to the all-at-once path.
- **Latency:** the host harness reports FIR's N + N/8 at 1024 to 4096 for revision 1 and today's for revision 0.
- **A/B (§5 of `phase6.md`):** every user through FancyBench `revisions`. A difference under −120 dB passes step 1 by a wide margin. MULTICOMP-S2 goes through steps 2 and 3 on hi-hats and the Master Linear preset.

## 6. CPU

§0.4's method: five runs, the median, the ratio to Comp at its defaults, on Windows and the Mac runner. The rows: FIR at 1024, 4096 and 32768 in each mode (expected −40 to −60 % on Windows from FIR-1, and about half the transforms again from FIR-2); EQ Linear at each length (the FFT share 2 to 4x faster); Verb's Hall preset and a 10 s IR (its worker's FFT share −30 to −45 %); MultiComp "Linear 4 bands" (about half the FFT time, −25 % of the products from MULTICOMP-6 and about −40 % more at the default crossovers from S2); DS Linear. The worst-callback column is FancyBench's p99 and max on the Bertom test, for FIR-3 and MULTICOMP-7.

## 7. Order of work

Five pushes, each green before the next:

1. Transforms and kernels, with their tests (no plugin changes, so CI runs in full).
2. `UniformConvolver`, `LinearCrossover2`, MultiComp and DS revision 2.
3. EQ revision 1.
4. FIR revision 1 (FIR-1, 2, 3).
5. Verb revision 1 (VERB-1, VERB-5).

Then the A/B on your clips, and the release.
