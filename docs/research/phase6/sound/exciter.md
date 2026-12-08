# Soul Exciter: Phase 6 sound review

Round 2 of Phase 6 (`../BRIEF.md`, "Round 2"): sound first, then performance and efficiency. Round 1 (`../exciter.md`) is reused for CPU, the hot spots and the list of leaders; its items are referred to by number. Notes only: nothing here is approved or built.

The two findings that matter most:

1. **Most of what Exciter adds is EQ, and that EQ has a notch at Freq.** The added path carries the high-passed signal itself as well as its harmonics. At the default Clip Boost, the harmonics sit 27 to 51 dB under that linear part (model, §2). The linear part goes through two Butterworth high-passes at Freq, one before the curve and one after it. Together they turn it 180° at Freq, so it cancels against the dry there. Drum Snap has a 4.4 dB notch at 2.2 kHz, and Harmonics 100 % with Mix Back 0 dB has a 6.9 dB notch, on quiet passages as well as loud ones. The Aphex Aural Exciter has the same effect by design, but shallower: its guide calls it "phase pulling", shows about 1 dB, and gives Type III a Null Fill control to fill it in [1]. The second high-pass is there to remove the curve's low intermodulation and DC (`docs/exciter.md`, "DSP"), and only the harmonics need it. Taking the linear part past it leaves a 1.15 dB dip on Drum Snap, close to Aphex's figure, for almost no CPU (S1).
2. **Against the signal, the harmonics rise 1 dB for every dB of input** (Character 50 %, model §2). So quiet passages get almost none, and the loudest highs get the most: sibilants, cymbal hits, and transients, which Punch raises further. Aphex's side chain has a compressor before its harmonics generator, and its Density switch "expands low level signals and compresses the highest peaks" [1]. Larsen and Aarts describe curves whose harmonic spectrum doesn't depend on level [5]. A level-normalised curve holds the harmonics at one level against the dry from −40 to −6 dBFS (S2).

The model is `exciter-sound-model.py`, beside this file.

## 1. What shapes the sound

In signal order. `plugins/exciter/src/ExciterDsp.cpp` unless named.

| Block | What it does to the sound | Code |
|---|---|---|
| Pre high-pass | 2nd-order Butterworth (Q 0.707) at Freq (500 Hz-16 kHz): what reaches the curve, and the first half of the linear part's phase turn | `:10`, `:222-225`, `:417` |
| Clip Boost | gain into the curve: raises the harmonics **and** the linear part | `:396`, `:418` |
| Band 2 | Freq 2 up to Freq, its own curve and oversampler; the same two high-passes (at Freq 2) | `:420-422`, `:464-471`, `:520-524` |
| Punch | weight 0.5-2 on the whole added part from a fast/slow follower ratio: up to +6 dB on attacks | `:235-257`, `:481-485` |
| Character | bias `0.75 × (1 − Character)` before the curve, `shape(bias)` subtracted: even harmonics at 0 %, odd only at 100 % | `:13-16`, `:275-283`, `:310` |
| Curve | cubic soft clip `x − 4x³/27`, ±1 beyond ±1.5: only 2nd and 3rd harmonics below the knee | `:38-55` |
| ADAA, oversampling | first-order ADAA; linear-phase FIR half-bands, 4x default; at Off the ADAA's half sample is on the linear part too | `:285-313`, `:449-472` |
| Post high-pass, low-pass | Butterworth at Freq again (removes low intermodulation and the bias's DC; the second half of the phase turn), and 0.45 fs | `:73-74`, `:512-513` |
| Harmonics × Mix Back | the added part's level: the linear shelf reaches +6 dB at Harmonics 100 %, Mix Back 0 dB | `:476-479`, `:514` |
| High cut, Width | on the whole added part | `:527-549` |
| Mix | delayed dry + added; ceiling and Auto gain after the engine | `:551-561`; `ExciterProcessor.cpp:246` |

## 2. Best-sounding methods

CPU is against Soul Exciter's own cost (round 1: 1.369 % at 4x on Windows at Harmonics 50 %, of which the oversampler is 94 %), and against Soul Comp at its defaults where useful.

| Block | Ours | Method judged best for sound | Why (who says so) | CPU against ours | Verdict | Source |
|---|---|---|---|---|---|---|
| The linear part and its null | through both high-passes: 180° at Freq; notch −4.4 dB (Drum Snap) to −6.9 dB (Harmonics 100 %, Mix Back 0), at every level | a side chain with one 2nd-order high-pass, so the null is about 1 dB, and a control to fill it (Aphex Type III: Tune, Peaking, Null Fill) | Aphex: the null "de-emphasise[s]" the Tune region, "often … desirable", but at Min "program material … would lose some presence"; their curves show a 1.1 dB dip with a 3.5-4.6 dB shelf | one more 2nd-order filter tick per channel at the base rate, under 1 % of Exciter | **should change** (S1) | [1], model |
| How harmonics follow level | static cubic: harmonics against the dry rise 1 dB per dB of input (−56 dB against the dry at −40 dBFS, −21 dB at −6 dBFS, Clip Boost 9) | the side chain compressed or normalised before the curve, so quiet passages get harmonics and loud ones aren't over-excited | Aphex's side chain has a "dynamic attenuation compressor"; Density High "expands low level signals and compresses the highest peaks"; homogeneous curves "produce a harmonics spectrum that is independent of level" (Larsen and Aarts); the model holds −27.6 dB at every level | a linked envelope (Punch's follower can be shared) and two multiplies per oversampled sample: about 2-4 % of Exciter | **taste** (S2) | [1], [5], model |
| Harmonic orders | 2nd and 3rd below the knee; higher orders only when the curve's ±1.5 limit is reached | low orders: the ear masks them better than high ones | Geddes and Lee: masking makes higher-order nonlinearities more audible | | best | [6] |
| Even and odd | Character: bias for even, symmetric for odd | same; Ozone's Warm mode is even harmonics "that decay quickly", Aphex's Timbre runs Even to Odd | ours behaves as both | | best | [1], [3] |
| Linear part at all | kept (an Aphex-style shelf) | kept: Aphex, Vitalizer and Clariphonic all mix a filtered copy of the signal back in, and the shelf is much of what people hear as "air" | parallel shelves are praised ("they sound so delicious"); the null, not the shelf, is the fault | | fine; "harmonics only" as an option (S3) | [1], [2], [8] |
| Transient emphasis | Punch (Wave 2) | Aphex's generator includes "considerations for transient and steady-state qualities"; Ozone's Tube mode "emphasi[ses] … transient attacks" | equal in kind | | fine | [1], [3] |
| Side-chain filter shape | Butterworth, fixed Q | Aphex's Peaking raises Q (a resonance at Tune, with a deeper dip before it) | a Soul EQ before Exciter does it | | fine | [1] |
| Aliasing | 4x, ADAA, −114.4 dBFS worst | same | round 1 | | best | round 1 |
| ADAA's half sample at Off | on the linear part: the top falls 1.1 dB at 20 kHz on Drum Snap (48 kHz) | no delay on the linear part | round 1's P6-EXCITER-5; S1 removes it, since the linear part no longer passes the curve | none | taken by S1 | model |

**The null at Freq (should change, S1).** The linear part of the added path is `HP2(Freq) × HP2(Freq)` times Clip Boost, Harmonics and Mix Back. Each 2nd-order Butterworth high-pass turns the phase by 90° at its corner, so at Freq the linear part is in antiphase with the dry. The model's low-level response (dry + linear part, in dB) is:

| Setting | Today: dip, at | Today: at Freq | Today: top | S1: dip, at | S1: at Freq | S1: top |
|---|---|---|---|---|---|---|
| Gentle Air (6 kHz) | −0.80, 7.0 kHz | −0.68 | +0.84 | −0.26, 3.8 kHz | +0.05 | +1.12 |
| Vocal Presence (3 kHz) | −1.35, 3.5 kHz | −1.15 | +1.80 | −0.43, 1.9 kHz | +0.13 | +1.89 |
| Drum Snap (2 kHz) | **−4.36, 2.2 kHz** | −3.78 | +4.56 | −1.15, 1.1 kHz | +0.97 | +4.62 |
| Warm Top (5 kHz) | −2.26, 5.7 kHz | −1.94 | +2.45 | −0.68, 3.0 kHz | +0.33 | +2.80 |
| Harmonics 100 %, Mix Back 0 | **−6.86, 2.2 kHz** | −6.02 | +5.93 | −1.57, 1.1 kHz | +1.76 | +6.00 |
| Band 2 at 500 Hz, gain 1 | **−6.15, 530 Hz** | | | −1.39, 270 Hz | | |

S1 splits the curve's output into its linear part and its harmonics: `shape(u + b) − shape(b) = u + h(u)`. Only `h(u)`, the harmonics, goes through the post high-pass, which still removes their low intermodulation and DC. The linear part is taken from the delayed dry through the pre high-pass at the base rate. The delayed dry is already latency-matched, and a time-invariant filter on it gives the same signal as filtering first and delaying after. ADAA runs on `h(x) = −4x³/27`, whose antiderivative is the current one minus `x²/2`. This leaves the null as Aphex sets it, about 1 dB and below Freq, and moves the presence back to Freq. It also takes away round 1's P6-EXCITER-5: at Off the linear part no longer carries ADAA's half sample, so the top end is the same as at 4x. Harmonics 0 % is still the delayed input bit for bit. If the blind test doesn't prefer it, it becomes S4's option instead, which is Aphex's Null Fill.

**Level dependence (taste, S2).** With a static curve the 2nd harmonic, against the signal, rises 1 dB for every dB of input, and the 3rd rises 2 dB. That's how a real overdriven stage behaves, and some people want it. But an exciter with a static curve leaves quiet passages untouched and puts most of its harmonics on the loudest highs, the sibilants and cymbals that engineers complain exciters make harsh [7]. With Clip Boost 9 dB, the model's harmonics against the dry are −56 dB at −40 dBFS and −21 dB at −6 dBFS, a range of 35 dB. Divide the side chain by a smooth envelope before the curve and multiply it back after, and the curve works at one level: the harmonics stay at −27.6 dB at every input level. Density blends the two (0 % is today's curve). Three points the design note must settle:
- The envelope must be slow enough not to add its own modulation: attack about 1 ms, release 30-50 ms, linked across channels. Punch's follower already does this (`:239`).
- A floor, about −50 dBFS, below which the envelope stops falling, so hiss isn't excited to full level. The Aphex hardware has an NR threshold for this [1].
- The multiply back is done inside the shaper loop with the per-sample envelope held across its oversampled samples, as the bias is (`:279-280`).

## 3. The leaders' sound

Round 1's leaders (`../exciter.md` §4), plus three praised mainly for their sound. "Ours" judges sound. Round 1's sources for who leads aren't searched again; for the leaders below with no new source, nothing new was looked for.

| Plugin | What people hear | How it's made | Ours |
|---|---|---|---|
| Aphex Aural Exciter (Type III; Waves, UAD) | "a dramatic increase in mid and high frequencies" from low-level added content; harsh when overdone [7] | side chain: drive, a dynamic attenuation compressor, a 2nd-order state-variable high-pass (Tune, Peaking, Null Fill), a harmonics generator whose output depends on level and transients (Harmonics, Timbre even-odd, Density), mixed back low [1] | **worse** on the null (S1) and on level control (S2); equal on Timbre (Character) and on transients (Punch) |
| iZotope Ozone Exciter | multiband colour, six modes | up to four bands, per-band mode (Warm, Retro, Tape, Tube, Triode, Dual Triode), Amount and Mix per band; Stereo, Mid/Side and Transient/Sustain modes in Ozone 12 [3] | **worse** on modes (one curve, by design: Soul Sature has the modes) and bands (two; round 1's EXCITER-6); missing Transient/Sustain (Punch is close) |
| Waves Vitamin, Process.Audio Sugar, FabFilter Saturn 2 | multiband enhancement | round 1 | as round 1 |
| Logic Exciter, Airwindows Exciter, Slate Fresh Air | round 1 | round 1 | as round 1 |
| **SPL Vitalizer** (sound) | "sounds very pleasant", so SPL itself warns of overuse; clarity and depth | no harmonics: a parallel filter network that "affects frequency and phase response over a very broad frequency range", damps dominant mids as Process rises, plus a coil-style (LC) high shelf; "shifting louder frequencies slightly in time" [2] | **different**: ours is the Aphex kind. Its damped mids are what our null does by accident, but Vitalizer sets the amount on purpose (S1, S4) |
| **Sonnox Oxford Inflator** (sound) | louder and warmer "reminiscent of good valve systems" with no pumping [4] | a full-band static curve with a Curve control (−50 subtle to +50 "exciting"), Effect mix, optional band split; "expansion (without a time constant)" [4] | **different job** (full-band loudness): Soul Sature's ground, no item |
| **Kush Clariphonic** (sound) | broad boost-only shelves, "very easy to go overboard … because they sound so delicious" [8] | a parallel EQ: boosts only, mixed with the dry (inferred from the review titles) | **equal in kind** to our linear part once S1 removes the notch; S3 lets the harmonics be used without it |

## 4. Sound mistakes

Only those round 1 didn't list.

| Mistake | Why it matters | Ours | Source |
|---|---|---|---|
| A parallel filtered copy summed in antiphase near its corner | a notch in the presence range at every level | **MISTAKE** `ExciterDsp.cpp:417` with `:512` (two HP2 at Freq: −4.4 dB on Drum Snap, −6.9 dB at Harmonics 100 %, Mix Back 0; Band 2 the same, `:422` with `:522`) | [1], model |
| Most harmonics on the loudest highs | sibilants and cymbals get the most excitement: the harshness people complain of | design choice (static curve), and Punch adds up to +6 dB on attacks; S2 | [1], [7], model |
| The linear shelf raises hiss | an exciter's linear part lifts noise as an EQ would; "most introduced a significant amount of hiss" | by design (the shelf); the curve adds almost nothing to hiss (harmonics −51 dB under the linear part at −30 dBFS); S3 removes the shelf when it isn't wanted | [7], model |

## 5. Proposed items

All are new-instance changes through Exciter's next DSP revision (P6-CORE-1), unless they add a parameter. Each goes through section 5 of `docs/phase6.md`.

**P6-EXCITER-S1. The linear part skips the post high-pass.** Better for everyone (A/B decides; if not preferred, it becomes S4's option). Priority: high. Effort: S (the split `shape = u + h(u)` with ADAA on `h`, the linear part from the delayed dry through a copy of the pre high-pass, in both bands; the THD read-out's and Auto gain's private copy follow; the auto-gain behaviour checked). CPU: one 2nd-order filter tick per channel and band at the base rate: under 1 % of Exciter. No parameter. Takes round 1's P6-EXCITER-5 with it. A/B: a drum bus and a vocal on Drum Snap and Vocal Presence, against today at matched loudness; then Harmonics 100 %, Mix Back 0, Freq 2 kHz on a mix. Tests: a −40 dBFS sweep on Drum Snap has no dip deeper than 1.5 dB (today 4.4); Band 2 likewise; harmonics (the Listen output with the linear part subtracted) identical to today's within −80 dB; Harmonics 0 % still the delayed input bit for bit; at Off, the sum at 20 kHz within 0.1 dB of the 4x sum.

**P6-EXCITER-S2. Density: harmonics that don't depend on level.** Taste. Priority: medium. Effort: M (envelope, floor and blend modelled in Python first, then the THD read-out and auto gain checked against it). CPU: about 2-4 % of Exciter (Punch's follower shared when both are on). Needs a parameter (approval): Density 0-100 %, default 0 %, in the EDIT drawer. The side chain is divided by a linked envelope (about 1 ms attack, 40 ms release, floor −50 dBFS) before the curve and multiplied back after it, blended by Density. A/B: a vocal with sibilants and a hi-hat-heavy drum bus at Clip Boost 9 dB, Harmonics 50 %, at Density 0 and 100 % at matched loudness. Tests: a 4 kHz tone from −40 to −6 dBFS at Density 100 % keeps its harmonics within 1 dB of each other (today a 35 dB range); below the floor they fall as today; at 0 % the output is today's to the bit.

**P6-EXCITER-S3. Harmonics only.** Taste. Priority: low. Effort: S once S1 is in (the linear part is a separate term; the option leaves it out). CPU: none (it saves the linear part's filter). Needs a parameter (approval): a toggle in the EDIT drawer, "Harmonics only", default off. Exciter then adds only what the curve creates: no shelf, no null, no hiss lift; the High cut and Width still act on it. A/B: a dull piano and a vocal through Harmonics only against the default, at matched loudness.

**P6-EXCITER-S4. Null Fill.** Taste. Priority: low, and only if S1 isn't adopted as the default. Effort: S. CPU: as S1. Needs a parameter (approval): Null Fill 0-100 % in the EDIT drawer; 0 % is today's null, 100 % is S1. The linear part is blended between the post-filtered and the unfiltered form, which is what Aphex's control does [1]. A/B: as S1, at 0, 50 and 100 %.

**Changes to round 1's items from the sound view.**
- P6-EXCITER-5 (ADAA's half sample at Off) is taken by S1; if S1 isn't adopted it stays a step-5 item.
- P6-EXCITER-6 (more bands) stays low: the sound evidence here is about the side chain's null and level, not the number of bands.
- The others are performance items and are unchanged.

## 7. The user's review (8 December 2026)

Approved: S1 (the linear part skips the post high-pass), S2 (Density) and S3 (Harmonics only). S4 (Null Fill) only if the blind test rejects S1. Each gets its design note first; the sound changes go through section 5's A/B and ABX.

## 6. Sources

1. Aphex Aural Exciter Type III and Big Bottom Pro plug-ins guide (block diagram with the dynamic attenuation compressor; Tune, Peaking, Null Fill and its response tables, "phase pulling"; Harmonics level- and transient-dependent; Timbre; Density; Mix): https://www.mslinn.com/assets/Aphex_Plugins_Guide_v80_56069.pdf ; hardware Model 250 manual (NR threshold): https://audiocircuit.dk/downloads/aphex/Aphex-Exciter_lll-ex-sm.pdf
2. SPL, Vitalizer MK2-T plug-in manual (no harmonics; filter network affecting frequency and phase broadly; Process damps dominant mids; LC-EQ; "very pleasant", A/B advised): https://media.uaudio.com/assetlibrary/s/p/spl_vitalizer_mk2-t_manual.pdf
3. iZotope, Ozone 8 Exciter help (modes: Warm even harmonics that decay quickly, Tube's transient emphasis): https://downloads.izotope.com/docs/ozone8/exciter/index.html ; Ozone 12 user guide (Stereo, Mid/Side, Transient/Sustain): https://www.bhphotovideo.com/lit_files/1372288.pdf
4. Sonnox, Oxford Inflator operation manual (static process, no pumping, Curve, valve-like warmth, band split): https://www.hhb.co.uk/wp-content/uploads/user_manual_20141103152803_18457.pdf ; review: https://producelikeapro.com/blog/sonnox-inflator-review/
5. E. Larsen, R. M. Aarts, *Audio Bandwidth Extension*, Wiley 2004, chapters 2.6 and 5.4 (non-linear devices; level-independent harmonic spectra; gain of the harmonics signal): https://www.sps.tue.nl/rmaarts/RMA_papers/aar04pu6F.pdf
6. E. R. Geddes, L. W. Lee, "Auditory Perception of Nonlinear Distortion – Theory", AES 115th Convention, 2003: http://www.gedlee.com/Papers/Distortion_AES_I.pdf
7. Engineers on exciter harshness, sibilance and hiss: https://www.reddit.com/r/audioengineering/comments/xyvfuv/how_to_deal_with_exciters_and_saturation_adding/ ; https://gearspace.com/threads/whats-the-general-opinion-of-using-exciters-in-the-mix.956419/
8. Kush Clariphonic: Tape Op review, https://tapeop.com/reviews/gear/88/clariphonic-parallel-eq ; forum consensus, https://realgearonline.com/thread/12378/kush-clariphonic-consensus
