# Soul Verb: Phase 6 sound review

Round 2 of Phase 6 (`../BRIEF.md`, "Round 2"): sound first, then performance and efficiency. Round 1 (`../verb.md`) is reused for CPU, the hot spots and the list of leaders; its items are referred to by number. Notes only: nothing here is approved or built.

Verb is a convolution reverb, so most of its sound is the IR, and the IR is made off the audio thread. That changes the usual trade-off: **every change to the Reverb generator costs no playing CPU at all.** The findings that matter most:

1. **The tails' top octaves ring far too long.** In a real space, air absorbs high frequencies by about 10 dB per second at 4 kHz, 36 at 8 kHz and 125 at 16 kHz (ISO 9613-1, 20 °C, 50 % RH), whatever the room. Our generator has no such term. Its High RT multiplier is one flat shelf above 4 kHz, and Damping's one-pole adds the same extra slope to every frequency above its cutoff. On the default IR, Concert Hall, the 16 kHz octave rings 0.61 times as long as 1 kHz; the same hall with air would ring 0.18 times as long. Cathedral: 0.51 against 0.10. Bright Hall: 0.97 against 0.21 (model, §2). Traer and McDermott found that real rooms' decay falls off at high frequencies, and that listeners heard IRs with unnatural decay profiles less as reverberation [3]. An "Air" term in the generator fixes it for no playing CPU (S1).
2. **Freeze makes steady notes rough.** It re-randomises every bin's phase each hop, with 85 ms frames at 48 kHz. On a held 440 Hz tone, that puts an 18 % envelope fluctuation in the 20-300 Hz range (model, §4), the range heard as roughness, which peaks near 70 Hz [6]. Frames four times longer bring it to 1.3 %; Paulstretch's manual describes the same trade-off: short windows grainy, long windows a smooth pad [7] (S2).
3. **Shimmer's grain crossfade dips 3 dB at 50 Hz.** The shared shifter's two heads cross with raised-cosine fades, which sum to 1 in amplitude. A reverb tail is diffuse, so the two heads are uncorrelated and their power dips 3 dB each crossing: 50 Hz at an octave up, again in the roughness range. Four heads a quarter grain apart keep both the amplitude sum and the power sum flat (S3).

The model is `verb-sound-model.py`, beside this file.

## 1. What shapes the sound

In signal order. `plugins/verb/src/` unless named.

| Block | What it does to the sound | Code |
|---|---|---|
| The IR (default: library Concert Hall, true stereo) | everything about the reverb's tone, length, density and early part | `VerbProcessor.cpp:213`, `library/recipes.json` |
| Reverb generator, noise | uniform noise kept with probability `0.02 + 0.98 d²` (Density 90 %: 81 %), scaled by `1/sqrt(p)`; Spread mixes a shared and an independent noise per path | `IrBuilder.cpp:556-565`, `:611-643` |
| Decay | one exponential at Decay, or three bands (Butterworth 4th order at 250 Hz and 4 kHz, independent noise per band, power complementary) with Low RT and High RT multipliers | `:591-642` |
| Damping | a one-pole low-pass whose cutoff falls from 20 kHz as `exp(-4 t d / Decay)`, floor 200 Hz, on the whole sum, early reflections included | `:620-621`, `:645-650` |
| Build-up | Room and Hall: the noise's probability and amplitude ramp linearly over Build-up; Plate: dense from the start | `:614-617` |
| Early reflections | image sources in a box (Room order 3, 62 reflections; Hall order 2, 24), wall factor 0.80 or 0.85 per bounce, `3 × gain` as one full-band sample each, rounded to the nearest sample | `:486-509`, `:577-589`, `:801-838` |
| Attack | raised-cosine fade-in of the tail | `:531-537`, `:673-676` |
| Decay module | STFT band split (8192 points), each band's envelope reshaped to its multiplier | `:1129-1424` |
| Echo, EQ, LP/HP, Trim, Reverse | echoes as single full-band samples; matched EQ; Butterworth 24 dB/oct | `:347-384`, `:295-345`, `:263-291` |
| Modulate | the tail after Start and a phase-randomised copy, crossfaded at equal power by a slow drifting LFO (no pitch change) | `IrBuilder.cpp:873-990`, `Convolver.cpp:353-395` |
| Convolution | exact (float), zero latency or 4096 | round 1 |
| Shimmer | loop through a 200 Hz high-pass and the shared two-head shifter in plain mode, grain 40 ms / \|1 − ratio\| | `VerbW3.cpp:241-325`, `fancy-core/include/fancy/dsp/PitchShifter.h:17-19,38` |
| Freeze | RMS magnitude of 8 Hann frames (4096 at 48 kHz, hop 1024), resynthesised with a new random phase step per bin each hop | `VerbW3.cpp:12-225`, `VerbW3.h:33-35` |
| Ducking, Gate | peak detector, 24 dB × amount, fixed 10 ms attack and 300 ms release; gate linear close | `fancy-core/include/fancy/dsp/WetDynamics.h:56-104` |

## 2. Best-sounding methods

The model replicates `addReverbExtended` (envelopes, density, bands, damping, early pattern) with numpy noise; it reads band energies, which don't depend on the noise's fine structure. Octave-band T30, as a ratio to 1 kHz, against the same space with air absorption added to a flat surface absorption (Sabine, the box's volume):

| IR | | 125 | 250 | 500 | 1k | 2k | 4k | 8k | 16k |
|---|---|---|---|---|---|---|---|---|---|
| Concert Hall (2.18 s) | ours | 1.31 | 1.23 | 1.02 | 1.00 | 1.01 | 0.94 | 0.68 | 0.61 |
| | with air | 1.06 | 1.04 | 1.02 | 1.00 | 0.94 | 0.76 | 0.44 | **0.18** |
| Cathedral (4.23 s) | ours | 1.43 | 1.32 | 1.04 | 1.00 | 0.98 | 0.94 | 0.63 | 0.51 |
| | with air | 1.11 | 1.09 | 1.05 | 1.00 | 0.89 | 0.62 | 0.29 | **0.10** |
| Bright Hall (1.88 s) | ours | 1.01 | 0.97 | 1.00 | 1.00 | 0.99 | 1.00 | 1.00 | 0.97 |
| | with air | 1.05 | 1.04 | 1.02 | 1.00 | 0.95 | 0.79 | 0.48 | **0.21** |
| Small Room (0.50 s) | ours | 0.99 | 1.04 | 0.99 | 1.00 | 1.00 | 0.91 | 0.69 | 0.63 |
| | with air | 1.01 | 1.01 | 1.01 | 1.00 | 0.99 | 0.93 | 0.78 | 0.49 |

"With air" is a floor, not a target: real surfaces absorb more at high frequencies too, so real halls fall faster still. The low end is ours by design (Low RT 1.3 gives a bass ratio of 1.26, a little over the 1.1-1.2 Beranek reports as preferred for large halls [1]); the top is where we're off. EDT against T30 stays within 0.93-1.23 in every octave, so Damping's sweeping cutoff doesn't curve the decay audibly: that question is closed.

CPU is against Soul Verb's own (round 1: 1.62-1.81x Comp with a 3 s IR in Zero latency) or Soul Comp at its defaults.

| Block | Ours | Method judged best for sound | Why (who says so) | CPU against ours | Verdict | Source |
|---|---|---|---|---|---|---|
| High-frequency decay | flat shelf above 4 kHz plus a one-pole sweep: 16 kHz rings 0.5-1.0x as long as 1 kHz | each frequency decays at its own rate, the room's plus air's (`343 × α(f)` dB/s) | Moorer put a low-pass in each comb loop for air and found it the most effective form [2]; Traer and McDermott: real IRs fall off at high frequencies, and listeners heard unnatural profiles less as reverb [3]; Beranek: preferred halls show "a clear decrease in the reverberation times above 1000 Hz" [1]; FabFilter made per-frequency decay a Decay Rate EQ [4] | none while playing (IR build) | **should change** (S1) | [1]-[4], model |
| Low-frequency decay | Low RT multiplier, Decay module | same | Beranek's bass ratio | | best | [1] |
| Echo density | 81 % of samples at Density 90: dense from the start | dense (velvet noise is heard as smooth from about 2000 pulses a second) | | | best | round 1 |
| Early reflections | single full-band samples, 3x the tail's sample level | each reflection filtered by its surfaces and partly scattered | real walls absorb more highs per bounce and scatter; spikes read as clicks on drums (inferred; not tested in the literature found) | none while playing | **taste** (S4) | [3], [8] |
| Stereo | Spread 100 %: independent left and right tails, near-identical early reflections | decorrelated tail, correlated early part | as a real pair of ears | | best | |
| Modulation | Modulate: crossfade of two decorrelated tails, no pitch change, opt-in | random delay modulation in algorithmic reverbs; Valhalla's random modulation "reduces metallic artifacts without the pitch change" of chorused modulation | Valhalla [5] | | fine (ours has no pitch change at all, which suits piano) | [5] |
| Freeze | random phase step per bin per hop, 85 ms frames: 18 % roughness on a held tone | longer frames (Paulstretch: long windows smooth) or phase advanced by each bin's frequency | roughness at 15-300 Hz AM, peak near 70 Hz [6]; Paulstretch's manual [7] | 16384-point frames: about +17 % of Freeze's resynthesis (+0.06x Comp), capture spike 4x | **should change** (S2) | [6], [7], model |
| Shimmer shifter | two raised-cosine heads, amplitude-complementary: −3 dB power dip at 50 Hz (octave up) on a diffuse tail | four heads a quarter grain apart: amplitude and power both flat | model; the power dip is at roughness rates [6] | shifter about 2x; Shimmer total +0.36-0.40x Comp today, estimate +0.1x more | **should change** (S3) | [6], model |
| IR swap | tail cut in 64 ms, equal-power bump | ring-out | round 1 | | P6-VERB-2: the sound view keeps it **high**: every module edit during playback drops the tail | round 1 |
| Ducking | fixed 10/300 ms, −50 to −20 dBFS ramp | adjustable release (most leaders give it) | | | fine; Room's file covers the shared ducker | |

**Air (should change, S1).** Today the decay rate at frequency f is `60 / (Decay × multiplier(band))` dB/s plus Damping's slope above its moving cutoff. S1 adds `343 × α(f)` dB/s, α from ISO 9613-1 at 20 °C, 50 % RH, to every frequency. It's applied the way the Decay module already works: the finished generator tail through an STFT (short frames, 1024 at 48 kHz, so the gain changes by at most 2.6 dB within a frame at 16 kHz), each bin multiplied by `exp(-α'(f) t)`. Cost: one more offline pass, about the Decay module's; nothing while playing. Size doesn't enter: air takes the same dB per second in any room, and it matters more the longer the decay. Bright Hall keeps more top than Concert Hall, as now, through High RT and Damping. Three points for the design note:
- The library is built from recipes at load, so the builder must keep today's tail for old projects: S1 goes behind Verb's DSP revision (P6-CORE-1), and the library's IRs and Equal loudness's trim come out of the new builder only in new instances.
- Air lowers the IR's high-frequency energy, so a new instance is a little darker and quieter at the top than the same preset today. Equal loudness's pink weighting moves by a fraction of a dB; check it in the model.
- Air scaled by a setting (0-100 %) is the taste version; at 100 % it's physics.

**Freeze (should change, S2).** The resynthesis keeps each bin's magnitude and turns its phase by a new random step every hop. A steady partial falls across about four bins of a Hann frame, and with independent random phases each hop their sum fluctuates at rates up to the hop rate (47 Hz at 48 kHz). Measured on a held 440 Hz tone: 18.2 % of the envelope in 20-300 Hz with 4096/1024; 5.5 % with 8192/2048; 1.3 % with 16384/4096. Advancing each bin's phase by its own frequency (a phase-vocoder freeze) gives 0.2 % in the ideal case of one known tone; with real material it needs the frequency estimated per bin and a little random phase left in, or it loops audibly at the frame length. The longer frame is the cheapest route to most of the gain, and it's the same code with a constant changed: frame 16384 at 48 kHz (341 ms, scaled with the rate as now), hop 4096, history ring 0.94 s. The capture then reads the last second of the wet, which for a reverb is what Freeze should hold. Pair it with round 1's P6-VERB-5 (packed capture, no allocation), whose spike grows four times with the frame.

**Shimmer heads (should change, S3).** The shifter is shared (`fancy::dsp::PitchShifter`; Soul Room's Shimmer uses it too, and Delay's pitch taps and Harmony may). Two raised-cosine heads sum to 1 in amplitude, which is right for a single dry voice, where the heads are correlated. In a reverb loop the input is a diffuse tail, the heads 20 ms apart are uncorrelated, and power dips 3 dB at each crossing: 50 Hz at an octave up, 25 Hz at a fifth. Four heads a quarter grain apart sum to exactly 2 in amplitude and to a flat power (model), so the dip goes for correlated and uncorrelated input alike. It belongs in the shifter as a mode the shimmer loops ask for; the other users keep theirs. CPU: the shifter's reads double; the shimmer loop as a whole is +0.36-0.40x Comp (round 1), and the shifter is part of that.

**Early reflections (taste, S4).** Each reflection is one sample at full bandwidth (`IrBuilder.cpp:583-586`), and it passes Damping's one-pole when the cutoff is still near 20 kHz (at 16 ms in Concert Hall, 19.8 kHz). Real reflections lose highs at each bounce and are partly scattered, so they arrive softer and slightly smeared. The cheap form, offline: a one-pole low-pass per reflection set by its bounce count (for example 0.85 per bounce at 1 kHz falling to 0.6 at 8 kHz), and a 1-2 ms burst of decaying noise sharing a part of its energy (a scattering coefficient of 0.2-0.3). The comb ripple of the reflection set is 5.4 dB, what any random set of impulses gives, so it isn't a regular flutter; the question is only how hard the reflections sound on transients, which is for the ears. No source tested it directly for plugins: marked inferred.

## 3. The leaders' sound

Round 1's leaders (`../verb.md` §4), plus two praised mainly for their sound. "Ours" judges sound.

| Plugin | What people hear | How it's made | Ours |
|---|---|---|---|
| Audio Ease Altiverb | real spaces: their actual high-frequency decay and early reflections | measured IRs | **worse** at the top (S1 closes most of it for generated IRs) and on early reflections (S4); equal on any IR a user loads |
| LiquidSonics Seventh Heaven / Reverberate | the Bricasti M7's decays, moving rather than static | Fusion-IR: many IRs played in sequence (round 1) | Modulate: **equal in idea**, two states; the M7's measured top end **better** than ours (S1) |
| Logic Space Designer | synthesized IRs with volume and filter envelopes | documented (round 1) | **equal**; Space Designer's filter envelope is our Damping; neither models air by default |
| Ableton Hybrid Reverb | Freeze and Shimmer pads | documented (round 1) | Freeze **worse** on held notes (S2); Shimmer equal, smoother with S3 |
| MeldaProduction MConvolutionEZ | a plain file convolver | | equal on files |
| **FabFilter Pro-R 2** (sound) | natural, adjustable tone of the decay | Decay Rate EQ: the decay time per frequency drawn with bell, shelf and notch bands, 25-400 % [4] | **worse**: three fixed bands and a one-pole; S1 gives the natural slope, the Decay module the bands |
| **Valhalla VintageVerb** (sound) | smooth, non-metallic tails | randomised delay modulation in Smooth Random, "reduces metallic artifacts without the pitch change" [5] | **equal in purpose** through Modulate (no pitch change at all); a static noise IR has no metallic modes to hide, so less is needed |

## 4. Sound mistakes

Only those round 1 didn't list.

| Mistake | Why it matters | Ours | Source |
|---|---|---|---|
| No air absorption in a synthetic tail | the top octaves hiss on long after the body: a fizzy, "digital" tail | **MISTAKE** `IrBuilder.cpp:620-642` (16 kHz at 0.51-0.97x the 1 kHz RT; 0.10-0.21x with air) | [1]-[3], model |
| Random phase per hop with short frames in a freeze | roughness (15-300 Hz fluctuation) on held notes | **MISTAKE** `VerbW3.cpp:162-177` with `VerbW3.h:33-34` (18 % on a held tone) | [6], [7], model |
| Amplitude-complementary grain fades on uncorrelated input | a 3 dB power dip at the grain rate | **MISTAKE** `PitchShifter.h:17-19` as used by `VerbW3.cpp:255` (50 Hz at an octave up) | [6], model |

## 5. Proposed items

All are new-instance changes through Verb's next DSP revision (P6-CORE-1), unless they add a parameter. Each goes through section 5 of `docs/phase6.md`.

**P6-VERB-S1. Air absorption in the Reverb generator.** Better for everyone (A/B decides). Priority: high. Effort: M (the STFT pass after the generator's tail, ISO 9613-1's α, modelled in Python first; the library and Equal loudness's reference checked). CPU: none while playing; IR build time about one Decay module. No parameter if adopted at 100 %; a 0-100 % "Air" generator setting if the user wants it as a choice (approval). A/B: a vocal and a snare through Concert Hall, Cathedral and Bright Hall at matched loudness, today against S1. Tests: octave-band T30 of the generator's tail matches the model's "with air" row within 10 % at 4, 8 and 16 kHz; at 1 kHz and below within 2 % of today; old projects' IRs bit-identical through the old builder.

**P6-VERB-S2. Freeze with frames four times longer.** Better for everyone. Priority: high. Effort: S (the frame constant, the history ring's size, and the capture spike handled with P6-VERB-5). CPU: about +17 % of Freeze's resynthesis (about +0.06x Comp on Windows), capture 4x as long once per Freeze. No parameter. A/B: a held piano chord and a pad frozen in a hall, today against S2. Tests: on a held 440 Hz tone, the 20-300 Hz envelope fluctuation under 3 % (today 18 %); the level over 60 s within the existing test's limit; Freeze automatable state renders bit-identical for old projects through the old frame.

**P6-VERB-S3. Four-head shifter for the shimmer loops.** Better for everyone. Priority: medium. Effort: M (a mode in the shared `PitchShifter`, used only by Verb's and Room's shimmer loops; the loop-gain and guard tests rerun). CPU: the shifter doubles; estimate +0.1x Comp on Shimmer. No parameter. A/B: a vocal and a guitar chord into Shimmer 50 %, octave up, Concert Hall. Tests: on uncorrelated noise through the shifter at ratio 2, the 50 Hz power ripple under 0.2 dB (today 3 dB); on a sine, the amplitude flat within 0.1 dB.

**P6-VERB-S4. Softer early reflections.** Taste. Priority: low. Effort: S (offline: per-bounce one-pole and a short scattered burst per reflection). CPU: none while playing. Needs a parameter if a choice (an Early "Diffuse" setting, approval); as a new default it needs none. A/B: a snare and a hand clap through Small Room and Drum Room. Tests: the reflection set's energy within 0.5 dB of today; above 8 kHz at least 3 dB down per second bounce.

**Changes to round 1's items from the sound view.**
- P6-VERB-2 (ring-out on an IR swap) stays high: it's the one fault every user hears while tweaking.
- P6-VERB-5 (Freeze capture) should be built with S2, which makes its spike four times larger.
- P6-VERB-7 (control-rate LFO) changes nothing audible at a 0.05-2 Hz rate; it stays a performance item.
- P6-VERB-11 (source position) stays low: S4 is the cheaper step toward better early reflections.

## 7. The user's review (8 December 2026)

Approved: S1, S2, S3 and S4. For S1 the user chose the setting if it has more benefits than a fixed 100 %, and it does: S1 is an "Air" generator setting, 0-100 %, at 100 % for Room and Hall in new instances and at 0 % for Plate (a plate has no air path). Bright or '80s-style tails stay possible, and an old project's generator reads as Air 0 %, which is today's tail. The design note settles where the setting sits in the Reverb module and whether the library's recipes carry their own value. S4 has no setting: the softer reflections become the new-instance default unless the A/B says otherwise. Each item gets its design note first; the sound changes go through section 5's A/B and ABX.

## 6. Sources

1. L. L. Beranek, "Concert hall acoustics—1992", JASA 92(1), 1992 (bass ratio; "a clear decrease in the reverberation times above 1000 Hz"; C80 −2 to +1 dB): https://www.scribd.com/document/825977464/Beranek-1992-Concert-hall-acoustics-1992
2. J. A. Moorer, "About this reverberation business", Computer Music Journal 3(2), 1979 (comb filters with a low-pass for air absorption the most effective form): http://articles.ircam.fr/textes/Moorer78b/
3. J. Traer, J. H. McDermott, "Statistics of natural reverberation enable perceptual separation of sound and space", PNAS 113(48), 2016: https://mcdermottlab.mit.edu/papers/Traer_McDermott_2016_reverberation.pdf
4. FabFilter, Pro-R 2 help, Decay Rate EQ: https://www.fabfilter.com/help/pro-r/using/decayrateEQ
5. Valhalla DSP, "Valhalla VintageVerb: the modes" (Smooth Random: randomised delay modulation reduces metallic artifacts without pitch change): https://valhalladsp.com/2023/02/10/valhallavintageverb-the-modes/ ; "Reverbs: diffusion, allpass delays, and metallic artifacts": https://valhalladsp.com/?p=647
6. H. Fastl, E. Zwicker, *Psychoacoustics*, chapter 11, roughness (rises from about 15 Hz, peaks near 70 Hz, 15-300 Hz): https://rd.springer.com/chapter/10.1007/978-3-540-68888-4_11 ; Salford acoustics: https://acoustics.salford.ac.uk/?p=716
7. Audacity manual, Paulstretch (short windows grainier, long windows a smooth pad): https://www.audacityteam.org/manual/effects/pitch-and-tempo/paulstretch
8. ISO 9613-1:1993, atmospheric absorption (formula as used in the model); Southern et al. on air absorption in large spaces: https://eprints.whiterose.ac.uk/142520/8/1.5096162.pdf
