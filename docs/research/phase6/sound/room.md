# Soul Room: Phase 6 sound review

Round 2 of Phase 6 (`../BRIEF.md`, "Round 2"): sound first, then performance and efficiency. Round 1 (`../room.md`) is reused for CPU, the hot spots and the list of leaders; its items are referred to by number. Notes only: nothing here is approved or built.

The findings that matter most:

1. **Room's top end changes with the sample rate and with Quality.** Most of the high-frequency decay at the defaults doesn't come from Damping. It comes from the linear interpolation of the modulated reads inside the loop (Eco and Normal), which is a small low-pass on every pass. At 48 kHz, Normal, Mod 25 %, the 8 kHz octave rings 0.59 times as long as Decay; with Mod at 0 (whole-sample reads) it rings 0.89; on High (Lagrange) 0.82. At 96 kHz the same project rings 0.85 at 8 kHz, at 192 kHz close to 1. So turning Mod up from 0, switching Quality, or opening the project at another rate changes the tone (model, §2). Dattorro warns that linear interpolation's filtering "is often overlooked" in recirculating loops [1].
2. **By luck, today's 48 kHz Normal default is close to a real space.** With the interpolation loss, the default's 8 and 16 kHz decay (0.59 and 0.26 of Decay) sit near what air absorption gives a space of 1.8 s (0.48 and 0.21, ISO 9613-1). The fix should keep that sound and make it hold at every rate, Quality and Mod setting: Damping designed in hertz, and the interpolation's loss either removed (all-pass interpolation) or counted into the damping filter (S1).
3. **Shimmer shares Verb's two-head shifter**, so it has the same 3 dB power dip at 50 Hz on a diffuse tail (`verb.md`, S3). The four-head mode fixes both plugins (S2).

The model is `room-sound-model.py`, beside this file.

## 1. What shapes the sound

In signal order. `plugins/room/src/RoomDsp.cpp` unless named.

| Block | What it does to the sound | Code |
|---|---|---|
| Early reflections | 16 taps per channel, 4-80 ms × Size, gains falling linearly, fixed polarity pattern, cross-fed 0.75/0.25; full bandwidth | `:80-85`, `:927-937` |
| Attack | 16 more taps rising as a raised cosine, when Attack is above 0 | `:90-102`, `:950-965` |
| Input diffusers | four all-passes per channel, 3.4-13.2 ms × Size | `:15`, `:975-990` |
| Late network | 8 (Eco) or 16 lines, 40-109 ms × (0.25 + 0.75 Size), fast Walsh-Hadamard, gains `10^(-3d/(fs T))` | `:11-12`, `:239-259`, `:664-760` |
| Damping | per line one-pole: T60 = Decay at DC, Decay × (1 − 0.7 Damping) **at Nyquist**: so its shape is fixed in samples, not in hertz | `:483-500`, `:713` |
| Low decay | first-order low shelf at 250 Hz in the loop | `:502-515`, `:716-723` |
| Modulation | per-line sine, 0.31-1.28 Hz × Mod rate, depth Mod × 0.6 ms, at 16-sample knots | `:250`, `:518-534`, `:678-680` |
| Read interpolation | linear (Eco, Normal) or 4-point Lagrange (High); whole samples when Mod is 0 and Size settled | `:681-702` |
| Freeze | gains to 1, damping and modulation off, input faded out | `:680`, `:707-711` |
| Shimmer | late output through the loop cuts, 200 Hz high-pass, the shared two-head shifter (plain), into the diffusers | `:1020-1040` |
| Wet | Low cut, High cut (Butterworth), reverb EQ, Width, Ducking (fixed 10/300 ms), gate | `:1045-1150` |

## 2. Best-sounding methods

T60 at each frequency as a ratio to Decay, at Room's defaults (Decay 1.8 s, Damping 45 %, Size 55 %), averaged over the 16 lines:

| | 1 kHz | 2 kHz | 4 kHz | 8 kHz | 12 kHz | 16 kHz |
|---|---|---|---|---|---|---|
| Damping only (Mod 0), 44.1 kHz | 1.00 | 0.99 | 0.96 | 0.88 | 0.79 | 0.72 |
| Damping only, 48 kHz | 1.00 | 0.99 | 0.97 | 0.89 | 0.81 | 0.74 |
| Damping only, 96 kHz | 1.00 | 1.00 | 0.99 | 0.97 | 0.93 | 0.89 |
| Damping only, 192 kHz | 1.00 | 1.00 | 1.00 | 0.99 | 0.98 | 0.97 |
| **Normal, Mod 25 % (default), 48 kHz** | | | 0.85 | **0.59** | 0.39 | **0.26** |
| High, Mod 25 %, 48 kHz | | | 0.96 | 0.82 | 0.59 | 0.37 |
| Normal, Mod 25 %, 96 kHz | | | 0.96 | 0.85 | | 0.59 |
| Air only, a 1.8 s space | 0.95 | 0.91 | 0.77 | 0.48 | 0.31 | 0.21 |

Linear interpolation with a fraction sweeping all values loses 0.20 dB per pass at 4 kHz, 0.81 at 8 kHz and 3.4 at 16 kHz (48 kHz); Lagrange 0.01, 0.14 and 1.9. With 26-72 ms lines that's 10-90 dB per second of extra decay at the top, more than Damping's own. Damping 100 % at 48 kHz with whole-sample reads only reaches 0.56 at 8 kHz.

CPU against Soul Room's own (round 1: Normal 2.56x Comp on Windows) or Soul Comp at its defaults.

| Block | Ours | Method judged best for sound | Why (who says so) | CPU against ours | Verdict | Source |
|---|---|---|---|---|---|---|
| High-frequency decay | Damping set at Nyquist, plus the interpolation's loss: the tone depends on rate, Quality and whether Mod is 0 | the decay per frequency set in hertz, the same at every rate and Quality: a target curve (air-like by default) and an absorption filter fitted to it, with the read's own loss counted in or removed | Jot: absorption filters matched to the wanted RT per frequency [2]; Dattorro: linear interpolation's filtering in a loop "is often overlooked", all-pass interpolation avoids it [1]; Moorer and Traer-McDermott on natural HF decay (`verb.md` [2], [3]) | coefficients at knots only; all-pass interpolation costs what linear does (one multiply-add and a state per line) | **should change** (S1) | [1], [2], model |
| Low-frequency decay | Low decay shelf, ×0.25-4 | same | Beranek's bass ratio (`verb.md` [1]) | | best | |
| Modulation | sines at 0.31-1.28 Hz, 0.6 ms at Mod 100 % | smoothed random modulation: Valhalla's Smooth Random "reduces metallic artifacts without the pitch change" of chorused modulation [3]; Lexicon's Spin and Wander, "at root, a kind of chorus" [4] | round 1's metallic figure is already fine (+3.7-4.1 dB peak), so the gain is the wobble's character, not ringing | none (Soul Chorus's smooth random at the same knots) | taste (round 1's P6-ROOM-5, unchanged) | [3], [4] |
| Early reflections | 16 full-band taps | reflections softened by their surfaces; Pro-R 2's Distance filters them by distance | as `verb.md` S4 (inferred) | one one-pole per channel on the reflection sum | taste (S3) | `verb.md` |
| Late network | 16-line FDN, Hadamard | same | round 1 | | best | round 1 |
| Freeze | lossless loop, modulation off | same; a moving frozen pad would need lossless (all-pass) interpolation | | | fine; S1's all-pass reads would let Freeze keep its modulation as an option | |
| Shimmer shifter | two raised-cosine heads: −3 dB power dip at the grain rate on a diffuse tail | four heads a quarter grain apart | `verb.md` S3 | estimate +0.1x Comp on Shimmer | **should change** (S2) | `verb.md` |
| Quality switch | ring-out | same | round 1 | | best (P6-ROOM-6 for the third change) | |
| Ducking | fixed 10/300 ms | same as Verb's, shared arithmetic | | | fine | |

**Rate- and Quality-independent tone (should change, S1).** Two ways, the choice for the design note:
- **A, all-pass interpolation in Eco and Normal.** Dattorro's first-order all-pass read has unity magnitude, so the modulation no longer darkens the tail, and Mod 0 to Mod 25 % no longer jumps in tone. Its cost is the same as the linear read. Its weakness is a short transient when the fraction moves fast, which Room's 16-sample knots and slow sines keep small; a Size sweep moves it faster and must be checked in the model. Then Damping alone sets the top, so Damping is redesigned in hertz: the per-line one-pole is fitted so its T60 at a reference frequency (8 kHz) is the same at every rate, and the default curve is today's 48 kHz Normal sound (0.59 at 8 kHz, 0.26 at 16 kHz), which is close to air's.
- **B, keep the reads, count their loss.** The mean loss of a linear read with a sweeping fraction is known (`1 − 2 fr(1 − fr)(1 − cos w)` averaged), and it has the same shape as the one-pole's loss at low frequencies (both about `1 − cos w`). So each line's damping coefficient can be lowered by that much and the sum kept on the target. Cheapest in code, but it can't go brighter than the read's own loss (Damping 0 % would still be dark on Normal), and the loss depends on Mod depth below about one sample.

A is the cleaner sound and costs no more CPU; it's the recommendation. High's Lagrange read stays (it's the better interpolator for pitch), with its smaller loss counted as in B.

## 3. The leaders' sound

Round 1's leaders (`../room.md` §4), plus one praised for its sound. "Ours" judges sound.

| Plugin | What people hear | How it's made | Ours |
|---|---|---|---|
| Valhalla VintageVerb | smooth, non-metallic halls; colour modes | random delay modulation in Smooth Random [3]; colour by era | **equal** on metallic ringing (round 1's figure); its random modulation is round 1's P6-ROOM-5 |
| FabFilter Pro-R 2 | natural, adjustable decay colour | Decay Rate EQ, per-frequency decay 25-400 % (`verb.md` [4]) | **worse**: Damping is one control fixed at Nyquist; S1 makes it behave in hertz |
| LiquidSonics Seventh Heaven / Cinematic Rooms | dense, hardware-like halls | Bricasti and room models | denser; ours is lighter on CPU |
| Lexicon PCM Native / UAD 224 | chorusing, moving tails | Spin and Wander, "a kind of chorus" [4] | **different**: ours has slow sines; P6-ROOM-5 adds random |
| Logic ChromaVerb, Ableton Reverb | stock rooms, Freeze | documented (round 1) | equal |
| Valhalla Supermassive, TAL-Reverb-4 | ambient washes; vintage plate | round 1 | equal for their use |
| **Relab LX480** (sound) | the 480L's halls: "smooth, fairly natural and controlled even at long decay settings" [5] | a recreation of the 480L's algorithms, including Random Hall (vendor) [5] | **equal in kind** at 48 kHz Normal; at other rates and Qualities ours changes colour, which the hardware (fixed rate) never does: S1 |

## 4. Sound mistakes

Only those round 1 didn't list.

| Mistake | Why it matters | Ours | Source |
|---|---|---|---|
| Damping defined at Nyquist rather than in hertz | the same project is brighter at 96 or 192 kHz (8 kHz: 0.89 of Decay at 48 kHz, 0.97 at 96, 0.99 at 192, Mod 0) | **MISTAKE** `RoomDsp.cpp:486-497` | [2], model |
| Linear interpolation's loss inside the loop counted as nothing | Mod 0 to Mod > 0 and Normal to High change the tone, more than Damping does (8 kHz 0.89 → 0.59, Normal 0.59 against High 0.82) | **MISTAKE** `RoomDsp.cpp:698-702` (round 1 noted the trade-off; the size of it is new) | [1], model |

## 5. Proposed items

All are new-instance changes through Room's next DSP revision (P6-CORE-1), unless they add a parameter. Each goes through section 5 of `docs/phase6.md`.

**P6-ROOM-S1. One tone at every rate, Quality and Mod.** Better for everyone. Priority: high. Effort: M (all-pass reads in Eco and Normal, Damping refitted in hertz with today's 48 kHz Normal curve as its default, High's Lagrange loss counted in; modelled in Python first; the Size-sweep transient checked). CPU: none added (all-pass costs what linear does; the coefficients are worked out at knots as now). No parameter: Damping keeps its range and meaning, "how much faster the highs die away". A/B: a snare and a vocal at 44.1, 48 and 96 kHz on Normal and High against today's 48 kHz Normal; the test is that they now sound alike, and like today's default. Tests: T60 at 4, 8 and 16 kHz within 5 % of the target at 44.1-192 kHz, all three Qualities, Mod 0 and 25 %; Freeze's 60 s level test still passes; old projects render bit-identical through the old engine.

**P6-ROOM-S2. Four-head shifter for Shimmer.** Better for everyone. Priority: medium. Effort: S once Verb's S3 builds the shifter mode. CPU: estimate +0.1x Comp with Shimmer on. No parameter. A/B and tests as `verb.md` S3, on Room's Shimmer 50 %.

**P6-ROOM-S3. Softer early reflections.** Taste. Priority: low. Effort: S (a one-pole per channel on the reflection sum, its cutoff falling with the tap's time; or with P6-ROOM-7's Distance). CPU: two one-poles per sample, negligible. A new default needs no parameter; as a choice it needs one (approval). A/B: a snare and a clap at Early reflections 0 dB, Size 30 %. Tests: the reflections' energy below 2 kHz within 0.5 dB of today.

**Changes to round 1's items from the sound view.**
- P6-ROOM-5 (random modulation) stays a taste item. With S1's all-pass reads, Mod no longer darkens the tail, so the sines' and the random walk's colours can be compared fairly; A/B them after S1.
- P6-ROOM-7 (Distance) gains a sound reason: it's the natural home for S3's filtering.
- P6-ROOM-6 (fade a dropped network) is unchanged.

## 7. The user's review (8 December 2026)

Approved: S1 (option A: all-pass reads, Damping in hertz, today's 48 kHz Normal tone as the target), S2 (the four-head shifter from Verb's S3) and S3 (softer early reflections as the new-instance default, with no parameter unless the A/B says otherwise). Each gets its design note first; the sound changes go through section 5's A/B and ABX.

## 6. Sources

1. J. Dattorro, "Effect design, part 1: reverberator and other filters", JAES 45(9), 1997 (high-frequency damping; linear interpolation's filtering "often overlooked"; all-pass interpolation): https://ccrma.stanford.edu/~dattorro/EffectDesignPart1.pdf ; part 2 (the all-pass interpolation formula): https://ccrma.stanford.edu/~dattorro/EffectDesignPart2.pdf
2. J.-M. Jot, A. Chaigne, "Digital delay networks for designing artificial reverberators", AES 90th Convention, 1991 (absorption filters set from RT per frequency): https://aes2.org/publications/elibrary-page/?id=5663
3. Valhalla DSP, "Valhalla VintageVerb: the modes": https://valhalladsp.com/2023/02/10/valhallavintageverb-the-modes/
4. Sound On Sound, on Lexicon's Spin and Wander: https://www.soundonsound.com/node/4921203?page=2
5. Sound On Sound, Relab LX480 Essentials review: https://www.soundonsound.com/reviews/relab-lx480-essentials ; Plugin Boutique, LX480 Complete (Random Hall): https://www.pluginboutique.com/product/2-Effects/17-Reverb/8017-LX480-Complete
