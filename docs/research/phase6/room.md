# Soul Room: Phase 6 DSP review

Code read: `plugins/room/src/RoomDsp.cpp` and `.h`, `RoomProcessor.cpp`, and from `fancy-core`: `PitchShifter.h` (Shimmer), `Biquad`, `Svf.h`, `Smoother.h`, `DelayTime.h`. Design note: `docs/room.md` (build plan with the CPU budget, "As built", Wave 1 to Wave 3). Model: `docs/research/room-model.py` (the spec, line for line), `room-w2-model.py`, `room-w3-prepush.py`. CPU: `docs/measurements/room.txt` and Wave 3's "As built": Normal 1.271 % on Windows = 2.56x Comp (1.108 % = 2.50x on the Mac), with Shimmer 100 % 3.03x; Eco 1.55 % and High 2.59 % against Comp 0.40 % in run 43415017352. Earlier research: `docs/enhancements.md` §14 (all eight items built); Soul Verb's review (`verb.md`) for the convolution side and the shared shimmer.

## 1. What ours does

One loop, one sample at a time, from `render()` in the model (`RoomDsp.cpp:735-1100`). Zero latency.

| # | Block | Where | Cost / latency |
|---|---|---|---|
| 1 | Smoothers (Size, Decay, Damping, Pre-delay, Mod, Width, cuts, EQ, Low decay, Attack, Shimmer, gains); Freeze ramp | `:760-812` | about 20 `next()` per sample |
| 2 | Knots every 16 samples on the absolute sample grid: modulation (`sin` twice per line), line gains (two `pow` per line, plus the Low decay shelf) only while Decay, Damping, Size or Low decay move, cut filters and EQ only while they move; Shimmer's loop energy | `:814-837`, `:596-636`, `:468-512` | 32 `sin` per knot in Normal (2 per sample) |
| 3 | Input history, stereo-interleaved `float` | `:862-864` | |
| 4 | Early reflections: 16 taps per channel, each a **linear-interpolated read with `std::floor`**, two gains | `:866-886` | 32 `floor` calls and 64 loads per sample |
| 5 | Attack (Wave 2): 16 taps over Attack, only when Attack is above 0 | `:891-913` | 0 at defaults |
| 6 | Input diffusers: four all-passes per channel, each a linear-interpolated read with `std::floor` | `:922-941` | 8 `floor` per sample |
| 7 | The network (8 lines Eco, 16 Normal, 16 with 4-point Lagrange in High): per line a modulated read (`std::floor`, linear or cubic), damping one-pole, Low decay shelf (only when not ×1), sum to L/R by sign; fast Walsh-Hadamard (orthonormal); write back with the diffused input | `:638-733` | 16 `floor` per sample; Normal reads linearly inside the feedback loop |
| 8 | A second network rings out after a Quality change, then stops | `:943-968` | 2x while ringing |
| 9 | Shimmer (Wave 3): the late output through loop cuts, a 200 Hz high-pass, the shared `PitchShifter`, the loop-energy scale and a guard; added to the next sample's diffuser input | `:970-989` | +0.24-0.29 % (Windows) |
| 10 | Wet: Low cut, High cut (biquads), reverb EQ (each band only while used), Width (M/S) | `:991-1019` | |
| 11 | Ducking: peak of the input or sidechain, `20·log10`, follower in dB, `pow` while active | `:1024-1043` | 1 `log10` + 1 `pow` per sample while Ducking runs |
| 12 | Gate (Wave 1): `20·log10` of the input level per sample while on; hold and linear close | `:1048-1070` | 1 `log10` per sample while on |
| 13 | Auto gain, Listen to ducking, Wet/Dry/Output, bypass | `:1072-1100` | |

Tail: reported from Decay, infinite while frozen (`RoomProcessor.cpp:257-262`), tripled while Shimmer is on. `ScopedNoDenormals` in `processAudio`. **No non-finite check on the input** (`:753-758`: `channels[0][i]` read straight into the history and network); only Shimmer's feedback is checked (`:987-988`).

## 2. Usual and best methods

| Block | Ours | Usual method | Best known method | Verdict | Source |
|---|---|---|---|---|---|
| Late reverb | FDN, 8 or 16 lines, orthonormal Walsh-Hadamard, per-line decay gains from length and RT60, one-pole absorption per line | FDN (Jot) or Schroeder/Dattorro all-pass loops | FDN with an orthonormal matrix and absorption filters matched to RT60 per band (Jot); Hadamard for its O(N log N) mix | best | [1], [2], [3] |
| Frequency-dependent decay | damping one-pole per line plus a Low decay shelf (Wave 2), gains recomputed only while moving | one-pole absorption | Jot's absorption filters; higher-order (graphic) absorption filters for exact RT per band (Schlecht-Habets, Välimäki) | fine (lows within 5 % of target, `docs/room.md` Wave 2) | [2], [4] |
| Modulation | 0.6 ms max per line, `sin` at 16-sample knots, linear between | per-sample LFO | control-rate LFO (ours) | best | [5] |
| Interpolation inside the loop | linear (Eco, Normal), 4-point Lagrange (High) | linear, which is a moving low-pass inside the loop: extra, modulation-dependent damping of the highs | all-pass interpolation inside a recirculating loop (Dattorro), or cubic | fine; documented trade-off with High as the cure | [5], [6] |
| Early reflections | 32 taps from an interleaved history | tap delay line | same | best | [3] |
| Input diffusion | 4 all-passes per channel | 4 all-passes (Schroeder, Dattorro) | same | best | [5] |
| Freeze | the loop made lossless (gains → 1, damping → 0, input → 0) | same | same, with an orthonormal matrix so the level holds (0.12 dB over 60 s, `room.txt`) | best | |
| `floor` per read | `std::floor` (a library call on MSVC without `/arch` or `/fp:fast`) for 56 reads per sample | `(int)` cast for positive positions | integer cast (Soul Chorus already does this, `ChorusDsp.cpp:39`) | **should change** (P6-ROOM-2) | `docs/chorus.md` "As built" |
| Input guard | none on the main input | sanitise | sanitise: one NaN in a feedback network stays for ever | **should change** (P6-ROOM-1) | `comp.md` §5 |
| Quality change | two networks, the old one rings out; a third change drops the ringing one at once | crossfade | ring-out (ours); fade the dropped one over 20 ms instead of cutting it | **should change**, low (P6-ROOM-6) | `verb.md` §2 |

## 3. Performance

| # | Hot spot | Where | Estimated gain | Output |
|---|---|---|---|---|
| a | `std::floor` for every interpolated read: 32 reflection taps, 8 all-passes, 16 lines, so 56 library calls per sample in Normal (more with Attack's 16 taps). Every argument is a positive delay in samples, where `(int) x` equals `floor(x)` | `:655`, `:868`, `:930` | Soul Chorus measured the same change (a cast floor) as part of 2.35x → 1.73x Comp; for Room an estimated 10-20 % | bit-exact (for positive finite arguments the cast and `floor` give the same integer) |
| b | Settled Size and Pre-delay make every reflection and all-pass length a whole sample (`docs/room.md` "As built"), so `fr` is exactly 0, yet both neighbours are loaded and the lerp computed | `:866-874`, `:930-934` | skip the second load when `fr == 0.0`: 40 loads and multiply-adds per sample | bit-exact (`a + 0·(b − a)` is `a` for finite values) |
| c | Modulation: `m1` of each knot is the next knot's `m0` (same expression with the same phase and rate), yet both are computed | `:509-510` | 16 `sin` per knot in Normal (1 per sample) | bit-exact while Mod rate is settled (reuse only when the argument is the same double) |
| d | Gate: `20·log10` of the level every sample while on, only to compare with Threshold | `:1052` | compare with a cached linear threshold (the bisection rule of `gate.md` P6-GATE-7) | bit-exact with that rule |
| e | Ducking: `log10` and `pow` every sample while Ducking is above 0, also when the wanted duck and the envelope are 0 | `:1033-1043` | skip below −50 dBFS (wanted exactly 0) once the envelope is 0 | bit-exact |
| f | The gate's hold and close steps are recomputed every sample from `targets` (two clamps, a division) | `:1050-1051` | per block | bit-exact |
| g | The 16 lines' damping one-poles run scalar; their states are contiguous, so two lines per SSE2 instruction would work, but the reads are gathers from 16 buffers | `:647-705` | small; not worth the complexity | |
| h | About 20 smoothers stepped per sample when settled | `:760-812` | a settled flag | bit-exact |

Already good: knots on the absolute grid (block-size independent, bit-identical offline); gains and filters recomputed only while moving; float lines in L2; interleaved history; parts that are off skipped (reflections at −inf, Attack 0, Ducking 0, shelves at ×1, EQ bands unused, Shimmer 0).

## 4. The leaders

Who is most used: 2026 reverb roundups name Valhalla VintageVerb (LANDR's "best all-around"), FabFilter Pro-R 2, Eventide, LiquidSonics, Lexicon and UAD among paid algorithmic reverbs, and Valhalla Supermassive and TAL-Reverb-4 as the free picks [7], [8], [9]; DAW stock: Logic ChromaVerb, Ableton Hybrid Reverb (its algorithmic side) and Reverb. The convolution leaders are in `verb.md`.

### Paid

| Plugin | Why most used | What sets it apart | How (documented / inferred) | Ours |
|---|---|---|---|---|
| Valhalla VintageVerb | "best all-around" [7] | 1970s/80s/Now colour modes, many algorithms (Concert Hall, Plate, Room, Chamber...), modulation, low and high multipliers | documented by Valhalla (not fetched); Sean Costello's blog on FDNs and modulation [10] | equal on Low decay, damping, modulation; **missing**: colour modes (bit depth, bandwidth of vintage units) and several algorithms (by design: one network) |
| FabFilter Pro-R 2 | in every list [7], [8] | Space (one control sweeping room size and decay), Decay rate EQ, post EQ, Character, Distance | documented by FabFilter (not fetched) | equal on decay EQ (Low decay + Damping) and post EQ (Wave 1); **missing**: Distance (early/late balance and filtering by distance) |
| LiquidSonics Seventh Heaven / Cinematic Rooms | in the lists [8] | Bricasti- and room-modelled algorithms, very dense | documented by LiquidSonics (not fetched) | denser algorithms; ours is lighter on CPU |
| Lexicon PCM Native / UAD Lexicon 224 | the classic algorithms [8] | random-modulated, chorusing tails ("spin and wander") | documented by vendors (not fetched); random modulation inferred | **worse**: ours modulates with sines; random modulation smooths the tail more (P6-ROOM-5) |
| Logic ChromaVerb (stock) | Logic's | 14 room types, damping EQ, Freeze | documented by Apple (not fetched) | equal on Freeze and damping |

### Free

| Plugin | Why most used | What sets it apart | How | Ours |
|---|---|---|---|---|
| Valhalla Supermassive | the free ambient standard [7] | huge feedback-delay networks, many modes, warp | documented by Valhalla (not fetched) | narrower; ours has Shimmer and Freeze for ambience |
| TAL-Reverb-4 | LANDR's free pick [7] | plate-like vintage algorithm, modulation | documented by TAL (not fetched) | equal |
| Ableton Reverb (stock) | Live's | early/late, diffusion, chorus modulation, Freeze | documented by Ableton (not fetched) | equal |

## 5. Common mistakes

| Mistake | Why it matters | Ours | Source |
|---|---|---|---|
| Too few lines or commensurate lengths: metallic ringing | ringing tones | OK: worst peak +3.67 to +4.07 dB over the third-octave average (limit +6) | `room.txt`, [1] |
| A non-orthonormal mixing matrix | decay and Freeze level drift | OK: Hadamard with `hScale` = 1/√N, exact for 16 (1/4) | |
| Decay gains not matched to each line's length | RT60 differs across lines, ringing modes | OK: `g = 10^(−3d/(fs·T))` per line | [2] |
| Linear interpolation inside a modulated loop | modulation-dependent HF damping | partly: Eco and Normal use it (by budget), High uses Lagrange | [5], [6] |
| Non-finite input entering a feedback network | NaN forever, silence until reload | **MISTAKE** `RoomDsp.cpp:753-758` | |
| Tail reported shorter than the reverb | offline renders cut the tail; hosts suspend the plugin | OK: tested at 0.5, 1.8 and 8 s; infinite while frozen | `room.txt` |
| Mono sum collapsing | thin mono | OK: −0.01 dB | `room.txt` |
| Parameter changes that click (Size, Pre-delay) | clicks | OK: smoothed, fractional reads while moving | `docs/room.md` |
| Quality or algorithm switch cutting the tail | tail drops out | OK: ring-out; **minor**: a third change cuts the ringing network at once | `verb.md` §2 |
| Denormals in the tail | CPU spikes | OK: FTZ | |
| Shimmer feedback running away | blow-up | OK: loop energy fit and a guard | `docs/room.md` Wave 3 |
| Library `floor` in inner loops | CPU | **MISTAKE** (perf) `:655`, `:868`, `:930` | §3 a |

## 6. Proposed Phase 6 items

**P6-ROOM-1. Sanitise non-finite input.** Kind: correctness. Priority: high. Effort: S. **Bit-exact** for finite input. Replace NaN and ±inf by 0 at `:753-758` (main) and on the sidechain read (`:1027`). Test: a block with a NaN, then audio: the output is finite and the reverb works; the legacy renders are identical.

*As built* (1 December 2026, every project): the input's left and right, and Duck's key, read a NaN or infinity as 0; the dry path and the bypass mix use the cleaned input. Test: `tests/RoomP6Tests.cpp`: with a NaN and infinities on the input and the key, three settings sets (plain, Duck from the sidechain, Freeze with Low decay and Attack) render exactly as with zeros there, and finite.

**P6-ROOM-2. Integer-cast floors.** Kind: performance. Priority: high. Effort: S. **Bit-exact.** No approval. §3 a. Expected: an estimated 10-20 % of Room. Test: every legacy render (`LegacyRoomW2Dsp`, W3) and the offline random-block test bit-identical; CPU rows Eco, Normal, High.

*As built* (1 December 2026, every project): every interpolated read's floor is the cast, one lower below zero (`floorToInt`), the same integer as `(int) std::floor` for any finite value in range. Test: five settings sets moving every 0.25 s (all three Qualities, Size, Pre-delay and Mod rate moving; Ducking and the gate; Duck from the sidechain and Listen; Freeze, Low decay and Attack; Shimmer, EQ and Auto gain) in random blocks against a frozen v1.7.4 copy (`tests/LegacyRoomV174Dsp.*`): identical. CPU (`room p6 cpu`, run 46568724860 (Windows) and 46564865704 (the Mac runner), Ducking 50 %), Eco, Normal, High: Windows −12 %, −9 %, −4 % (1.186 % to 1.040 % at Eco); the Mac runner −15 %, −5 %, −6 %.

**P6-ROOM-3. Whole-sample reads when settled; reuse the knot's sine.** Kind: performance. Priority: medium. Effort: S. **Bit-exact.** §3 b, c. Expected: 40 loads and multiply-adds plus 1 `sin` per sample. Test: legacy renders identical.

*As built* (1 December 2026, every project): a reflection or all-pass read whose fraction is exactly 0 (settled Size and Pre-delay) loads one sample; each knot's m0 is the last knot's m1 while Mod rate hasn't moved (the same expression; a Quality change or a new Mod rate works both out again). Test: as P6-ROOM-2.

**P6-ROOM-4. Gate and Ducking without per-sample `log10`/`pow` while idle; per-block constants.** Kind: performance. Priority: low. Effort: S. **Bit-exact.** §3 d, e, f, h. Test: legacy renders with Gate and Ducking on.

*As built* (1 December 2026, every project), Ducking and the gate's constants: Ducking's `log10` only between its clamp's ends (-50 and -20 dBFS, with 1e-9 margins), no `pow` at no reduction; the gate's hold and close step once a block. The gate's threshold test in the linear domain (1 December 2026, run 46635717250): the input level is compared with the smallest double whose `20 log10 (max (level, 1e-9))` is over the threshold (`RoomDsp::smallestLevelOver`, bisection on the same expression as P6-GATE-7), found again only when the threshold moves. Test: as P6-ROOM-2, plus a sixth set with the threshold moving each step, and the edge checked eight doubles each way for 2010 thresholds. CPU (`room p6 cpu`, now with the gate on), Eco, Normal, High: Windows −15 %, −14 %, −11 % (1.524 % to 1.302 % at Eco); the Mac runner −7 %, −25 %, −4 %, all of Room's Phase 6 so far against v1.7.4.

**P6-ROOM-5. Random (smoothed noise) modulation as a choice.** Kind: quality / feature. Priority: low. Effort: S. **Needs a parameter** (approval); default keeps today's sines. Lexicon-style random modulation spreads the tail's modes without a periodic pitch wobble (inferred from vendor descriptions; Costello's posts on modulated reverbs [10]). Reuse Soul Chorus's smooth random (hashed values, smoothstep), on the same 16-sample knots. Test: the metallic-ringing figure at Mod 50 % no worse than with sines; Freeze still within 0.2 dB over 60 s.

*Deferred to step 6* (parameter).

**P6-ROOM-6. Fade, not cut, a ringing network dropped by a third Quality change.** Kind: correctness. Priority: low. Effort: S. **Changes output** only in that case. Fade it over 20 ms (as `verb.md` P6-VERB-2 proposes for its convolvers). Test: three Quality clicks within 1 s: no step larger than 1.5 × the signal's own.

*Step 5* (it changes the sound, rarely).

**P6-ROOM-7. A "Distance" control (Pro-R 2).** Kind: feature. Priority: low. Effort: M. **Needs a parameter and layout** (approval). Distance moves the early/late balance, high-cuts the early reflections and adds pre-delay together, so one knob places the source. Model first; default keeps today's.

*Deferred to step 6* (parameter and layout).

## 7. Sources

1. J.-M. Jot, A. Chaigne, "Digital delay networks for designing artificial reverberators", AES 90th Convention, 1991: https://aes2.org/publications/elibrary-page/?id=5663
2. J. O. Smith, Physical Audio Signal Processing, "Feedback delay networks" and "Achieving desired reverberation times": https://ccrma.stanford.edu/~jos/pasp/Feedback_Delay_Networks_FDN.html
3. V. Välimäki, J. D. Parker, L. Savioja, J. O. Smith, J. S. Abel, "Fifty years of artificial reverberation", IEEE TASLP 20(5), 2012: https://ieeexplore.ieee.org/document/6142073
4. S. J. Schlecht, E. A. P. Habets, "Accurate reverberation time control in feedback delay networks", DAFx 2017: https://dafx.de/paper-archive/details/u4PbCcuhw94HZf0EWOML-g
5. J. Dattorro, "Effect design, part 1: reverberator and other filters", JAES 45(9), 1997: https://ccrma.stanford.edu/~dattorro/EffectDesignPart1.pdf
6. J. O. Smith, "Delay-line interpolation": https://ccrma.stanford.edu/~jos/pasp/Delay_Line_Interpolation.html
7. LANDR, the 15 best reverb plugins in 2026 (free and paid): https://blog.landr.com/best-reverb-plugins
8. Gear4music, best reverb plugins: https://www.gear4music.com/blog/best-reverb-plugins
9. Dubspot, the best reverb plugins in 2026: https://blog.dubspot.com/best-reverb-plugins-2026
10. S. Costello (Valhalla DSP), blog posts on reverb design and modulation: https://valhalladsp.com/blog/
