# Soul Sature: Phase 6 sound review

Round 2 of Phase 6 (`../BRIEF.md`, "Round 2"): sound first, then performance and efficiency. Round 1 (`../sature.md`) is reused for CPU, the hot spots and the list of leaders; its items are referred to by number. Notes only: nothing here is approved or built.

The finding that matters most: **every Sature Type is a fixed curve, and every filter in the saturated path is a fixed EQ.** Tape's "high-frequency loss" and Tone both act on the whole saturated band, at every level. So they dull or tilt quiet passages exactly as much as loud ones. The saturators praised for their sound do the reverse:
- u-he Satin and Klanghelm IVGI boost a range before the curve and cut it back after it (pre- and de-emphasis). Quiet signals come out flat, and only loud ones in that range saturate and compress.
- Satin, IVGI and Soundtoys Decapitator respond to the signal's level over time: bias, hysteresis or drift.

The model (`sature-sound-model.py`, beside this file) shows what emphasis changes; the table is in §2.

## 1. What shapes the sound

In signal order. `plugins/sature/src/SatureDsp.cpp` unless named; curves in `fancy-core/include/fancy/dsp/Saturation.h`.

| Block | What it does to the sound | Code |
|---|---|---|
| Input trim, Mid/Side, Pre cuts | what reaches the curve; the Pre cuts (item 37) aren't undone after the curve, so they also change the tone of the band | `:617-667` |
| Band split | 48 dB/oct Low and High edges; outer bands with their own Drive | `:669-717` |
| Drive and the curve | six fixed curves: Tape `u/√(1+u²)`, Tube (its negative half limited at 1.4), Transistor and Clip (quadratic knees), Diode, Fold; Character's bias and blend; Offset | `Saturation.h:31-130`; `:900-903` |
| ADAA, 4x minimum phase | aliasing control; Off runs the curve without ADAA | `Saturation.h:199-221` |
| Tape HF loss | a one-pole at 12 kHz on the saturated band, blended in from Drive 12 dB to fully in at 36 dB, **at every level** | `:903`, `:960`; `Saturation.h:231-256` |
| Tone | ±6 dB tilt at 1 kHz on the saturated band, after the curve: a fixed EQ | `:904`, `:961` |
| Auto gain | a static table measured on pink noise at −18 dBFS (LUFS); never a follower | `docs/sature.md` Decision 6 |
| `added` and the matched path | only the difference is added, so outer bands and the dry signal stay exact | `docs/sature.md` "Signal path" |
| Spread, DC filter, Wet/Dry | width of the added part; 5 Hz on the added part only | `:737-830` |

## 2. Best-sounding methods

CPU is against Soul Sature's own cost (round 1: 1.78 % at 4x on Windows, 1.09 % on a mono bus after P6-SATURE-1), and against Soul Comp at its defaults where useful.

| Block | Ours | Method judged best for sound | Why (who says so) | CPU against ours | Verdict | Source |
|---|---|---|---|---|---|---|
| Tape's HF loss | a fixed one-pole on the whole band, blended in with Drive; quiet signals lose 1.5 dB at 10 kHz and 2.3 dB at 15 kHz at Drive 24 (model) | record pre-emphasis before the curve, playback de-emphasis after it: quiet passages stay flat, loud highs saturate and compress first | Satin lists "compression of high frequencies" among tape's non-linearities and explains the record pre-emphasis behind it; IVGI's HF+ response is "saturating and compressing high frequencies more (tape like)" | two first-order filters per base-rate sample per channel (they're linear, so they can run outside the oversampler): about 1-2 % of Sature's cost; the one-pole they replace goes | **should change** (S1) | [1], [2], model |
| Head bump | none | a low-frequency bump of a few dB that depends on tape speed: around 60 Hz at 15 ips, 120 Hz at 30 ips | Rupert Neve's 542 and Satin both model it; Decapitator's Thump adds a few dB "right at" the low cut | one biquad at the base rate: under 1 % | **taste** (S4) | [1], [3], [4] |
| Which frequencies saturate | Low/High band and outer bands choose *where*; Pre cuts change what's driven but aren't undone; Tone is after the curve | a bipolar "response" tilt: emphasis before the curve and its exact inverse after it, so one knob moves the saturation towards the lows or the highs with no EQ change at low level | IVGI's RESPONSE ("a bunch of pre- and de-emphasis filters", LF+ to HF+); HG-2's Saturation Frequency (Low, Flat, High); Satin: NAB's record low shelf "adds more saturation on the bass" | as S1: about 1-2 % | **taste** (S2) | [1], [2], [5] |
| Tube | a fixed asymmetric curve | asymmetry that moves with the signal: in a tube stage, grid conduction charges the coupling capacitor and shifts the bias, so loud passages and transients distort differently from quiet ones ("blocking") | Pakarinen and Yeh's review: the bias "dynamically varies … leading to dynamically varying transient distortion"; simulated by a feedback loop with a DC-blocking filter | an envelope follower and one add per oversampled sample: about 3-5 % of Sature | **taste** (S3) | [6] |
| Static curves with ADAA | six curves with exact antiderivatives, 4x | same; curves are fine | no evidence that any one static curve sounds better; Decapitator's and HG-2's character come from filters, stages and dynamics around their curves (documented in outline) | | best | [4], [5] |
| Asymmetry | Character's bias and Offset | same | IVGI: symmetric = "strong compressing character", asymmetric = "more transparent"; ours behaves the same way | | best | [2] |
| Auto gain | static loudness table at −18 dBFS pink noise | same; IVGI is "internally calibrated to 0VU = −18 dBFS" | a follower would pump | | best | [2] |
| Drift | none (round 1's P6-SATURE-6) | slow random variation of every internal process | IVGI: "Controlled Randomness … all internal processes are modulated to some extent"; it "contributes to the liveliness" | a smoothed random walk per block: negligible | **taste** (SATURE-6, unchanged; now documented) | [2] |
| Hysteresis | none | Jiles-Atherton magnetisation with an RK4 solver (ChowTape) | the most detailed open model of tape's memory; it also makes hiss from the bias signal | high: four evaluations of a Langevin function per sample, oversampled, no ADAA possible (it has memory), so likely 8x or more: probably 5-10 × Sature (estimate) | **taste**, low (S5) | [7] |
| Serial stages | one curve | two stages in series, pentode (even) then triode (odd), with a parallel band-limited stage (HG-2) | it lets the even and odd colours be set apart and summed | about 2 × the shaper | fine: Character and Offset already split even and odd; two instances in series do the rest | [5] |
| Aliasing | 4x + first-order ADAA by default | same; aliasing's "dissonant" sound is what marks cheap distortion | the review names aliasing as the mark of low-cost digital distortion; ours is at round 1's figures | | best | [6], round 1 |

**Tape's high-frequency loss (should change, S1).** Today the loss is a one-pole low-pass applied to everything the saturated path puts out (`:903`). Its amount depends only on Drive (`TapeLoss::amountFor`), so it's an EQ that gets darker as Drive goes up, at every level. Real tape and the models praised for it lose highs because loud highs saturate first. The record EQ boosts them before the tape and the playback EQ cuts them back. The model compares the two at 4x of 48 kHz: the soft curve, 12 dB of first-order pre-emphasis at 3 kHz, then its exact inverse. Each figure is the output at the tone's frequency against the input, before auto gain:

| Drive, input | 100 Hz | 1 kHz | 10 kHz | 15 kHz |
|---|---|---|---|---|
| 24 dB, −40 dBFS, today | −0.1 | −0.1 | **−1.5** | **−2.3** |
| 24 dB, −40 dBFS, emphasis | −0.1 | −0.2 | −1.0 | −1.1 |
| 12 dB, −12 dBFS, today | −2.4 | −2.4 | −2.4 | −2.4 |
| 12 dB, −12 dBFS, emphasis | −2.4 | −4.4 | **−10.2** | **−10.4** |
| 24 dB, −3 dBFS, today | −19.0 | −19.0 | −20.4 | −21.3 |
| 24 dB, −3 dBFS, emphasis | −19.1 | −22.9 | **−30.6** | **−30.8** |

Today, compression is the same at every frequency, and the highs lose a fixed amount at every level. With emphasis, quiet passages stay flat. At Drive 12 dB the −40 dBFS row is within 0.1 dB, and at Drive 24 the curve already bends at −40 dBFS. Loud highs are held back by up to about 10 dB more than the lows: that's the "softened top" of tape. The figures assume a lot of emphasis; the design note would tune it, from Satin's and the IEC curves' corners. The emphasis filters are linear, so they can run at the base rate, outside the oversampler. They're applied to the band before the up-sampler and after the down-sampler, the matched path stays as it is, and `added` stays exact at Drive 0. This replaces the one-pole, and it changes Tape's sound for new instances. If the blind test doesn't prefer it, it becomes S2's option instead.

## 3. The leaders' sound

Round 1's leaders (`../sature.md` §4), plus three praised mainly for their sound. "Ours" judges sound.

| Plugin | What people hear | How it's made | Ours |
|---|---|---|---|
| Soundtoys Decapitator | warm, punchy, "attitude" on drums; each style a different colour | five styles modelled on an Ampex tape machine, EMI and Neve channels and others; low and high cut, Tone, Punish, Thump (a few dB of bass boost at the low cut), "respond[s] authentically to the dynamics" [4] | equal on curves and cuts; **worse** on the dynamic response (S3) and on Thump (S4) |
| FabFilter Saturn 2 | clean multiband colour | bands, styles, per-band dynamics and modulation (round 1) | **missing** per-band dynamics (round 1; `enhancements.md` §13) |
| XLN RC-20 | lo-fi colour | noise, wobble, distortion | not our category |
| SSL X-Saturator / Fusion Vintage Drive | console density | inferred: drive with density | equal in kind |
| Baby Audio TAIP | tape | neural network | out of scope |
| Softube Saturation Knob | quick warmth | three bias modes | equal |
| Klanghelm IVGI | subtle bus warmth to dense dirt; "lively" | RESPONSE (pre- and de-emphasis, LF+ to HF+), ASYM MIX, controlled randomness, a dynamic response, crosstalk; calibrated to −18 dBFS [2] | **worse**: no emphasis (S1, S2), no drift (SATURE-6), no dynamic response (S3) |
| Ableton Saturator | stock, flexible | curves, Color EQ | equal |
| **u-he Satin** (sound) | reviewed as a contender for "the best tape simulation" [8]; glue on a drum bus | record and playback EQ standards (NAB, IEC/CCIR at 7.5 and 15 ips) around the tape stage, pre-emphasis, compression of high frequencies, head bump, gap width, wow, flutter, hiss [1] | **worse**: Tape has no emphasis or head bump (S1, S4) |
| **ChowTapeModel** (sound) | warm tape distortion, realistic flutter; free and open source | Jiles-Atherton hysteresis, RK4 solver; bias-signal hiss [7] | **missing**: no memory (S5, low) |
| **Black Box HG-2** (sound) | "tube sweetness", body, Air | pentode (even) then triode (odd) in series, a parallel band-limited saturation (Low, Flat, High), Air after the tubes [5] | equal on band selection (Low/High, outer bands); serial stages by two instances; **worse** on band emphasis (S2) |

## 4. Sound mistakes

Only those round 1 didn't list.

| Mistake | Why it matters | Ours | Source |
|---|---|---|---|
| "Tape" HF loss as a fixed EQ | dulls quiet passages as much as loud ones; the opposite of what tape does | **MISTAKE** `SatureDsp.cpp:903` with `Saturation.h:231-256` (model: −1.5 dB at 10 kHz on a −40 dBFS tone at Drive 24) | [1], [2], model |
| Pre filters not undone after the curve | the tone changes along with what's driven | by design for the Pre cuts (item 37, documented); S2 adds the undone kind | `docs/sature.md` item 37 |
| Static curves only | the same distortion on every transient and sustain, the "flat" sound people describe in cheap saturators | design choice (S3) | [6] |

## 5. Proposed items

All are new-instance changes through Sature's next DSP revision (P6-CORE-1), unless they add a parameter. Each goes through section 5 of `docs/phase6.md`.

**P6-SATURE-S1. Tape: record and playback emphasis replaces the fixed HF loss.** Better for everyone (A/B decides; if not preferred, it becomes S2's option). Priority: high. Effort: M (the emphasis curve tuned in Python first, then the auto-gain table rebuilt for Tape). CPU: about 1-2 % of Sature, less the one-pole it replaces. No parameter. A first-order pre-emphasis before the up-sampler and its exact inverse after the down-sampler, on Tape (`curve.tape` weight) and its outer bands. A/B: a drum bus and a bright acoustic guitar at Drive 12 and 24 dB, Tape, auto gain on, against today's Tape at matched loudness. Tests: a −40 dBFS sweep at Drive 12 is flat within 0.2 dB, 20 Hz to 20 kHz (today −2.3 dB at 15 kHz from Drive 24); at −6 dBFS a 10 kHz tone loses at least 6 dB more than a 100 Hz tone; Wet 0, Dry 0, Drive 0 is still flat within 0.1 dB.

**P6-SATURE-S2. Response: saturation tilted towards the lows or the highs.** Taste. Priority: medium. Effort: S (Comp's Character already has the emphasis and de-emphasis code, `CompDsp.cpp:94-96`). CPU: as S1. Needs a parameter (approval): Response, −100 (lows) to +100 (highs), default 0, in the EDIT drawer. A bipolar first-order emphasis (up to ±12 dB, pivot 1 kHz) before the curve and its exact inverse after it, for every Type. Unlike Tone and the Pre cuts, it leaves the tone of quiet passages unchanged. A/B: bass guitar at Response −100 against a Pre low cut giving the same distortion; a vocal at +100 against Tone +6.

**P6-SATURE-S3. Tube's bias moves with the signal.** Taste. Priority: medium. Effort: M (modelled first, with the auto-gain table rebuilt). CPU: about 3-5 % of Sature. Needs a parameter (approval), "Dynamic" 0 to 100 %, default 0, or a new Type, "Tube (dynamic)". As the review's feedback loop: a rectified, low-passed copy of the driven signal (attack about 5 ms, release about 100 ms) shifts the bias, and its DC is subtracted, so a transient's start distorts differently from its sustain. A/B: a snare and a piano at Drive 12, Tube, against static Tube at matched loudness.

**P6-SATURE-S4. Head bump on Tape.** Taste. Priority: low. Effort: S. CPU: one base-rate biquad, under 1 %. Needs a parameter (approval), or it comes with S1 as part of Tape (then better for everyone if the A/B agrees): a peak of up to +2 dB at 60 Hz, applied to `added`'s linear part as S1's filters are. A/B: a bass DI and a kick, Tape at Drive 12, with and without.

**P6-SATURE-S5. A hysteresis Tape type.** Taste. Priority: low. Effort: L. CPU: an estimated 5-10 × today's Sature (four Langevin evaluations per sample, with no ADAA possible, so 8x at least); measure before deciding. Needs a parameter value (a new Type: approval). Only if S1 doesn't satisfy. A/B: against S1's Tape on a drum bus.

**Changes to round 1's items from the sound view.**
- SATURE-6 (fluctuation) stays low. It's now documented by Klanghelm ("all internal processes are modulated").
- The others are performance items and are unchanged.

## 7. The user's review (8 December 2026)

Approved: S1 (emphasis replaces the fixed HF loss; if the blind test doesn't prefer it, it becomes S2's option), S2 (Response), S3 (dynamic Tube) and S4 (head bump). S5 (hysteresis) only if S1 isn't enough; otherwise it's dropped. Each gets its design note first; the sound changes go through section 5's A/B and ABX.

## 6. Sources

1. u-he, Satin user guide (pre-emphasis, compression of high frequencies, head bump, NAB and IEC/CCIR curves): https://medias.audiofanzine.com/files/satin-user-guide-472539.pdf ; product page (NAB adds saturation on the bass): https://u-he.com/products/satin/
2. Klanghelm, IVGI 2 manual (RESPONSE: pre- and de-emphasis; ASYM MIX; calibrated to −18 dBFS): https://klanghelm.com/docs/IVGI2-manual.pdf ; product page (dynamic response, controlled randomness): https://klanghelm.com/contents/products/IVGI.html
3. Rupert Neve Designs, 542 Tape Emulator (head bump around 60 Hz at 15 ips, 120 Hz at 30 ips): https://rupertneve.com/products/542
4. Soundtoys, Decapitator manual (styles, Tone, Thump, Punish, dynamics): https://www.soundtoys.com/wp-content/uploads/Decapitator-Manual.pdf ; Thump: https://static.bhphoto.com/lit_files/89645.pdf
5. Black Box Analog Design HG-2 manual (pentode and triode in series, parallel saturation Low/Flat/High, Air): https://media.uaudio.com/support/manuals/dd/Black+Box+Analog+Design+HG-2+Manual.pdf
6. J. Pakarinen, D. T. Yeh, "A Review of Digital Techniques for Modeling Vacuum-Tube Guitar Amplifiers", Computer Music Journal 33(2), 2009 (dynamic bias, blocking distortion, aliasing): https://direct.mit.edu/comj/article-pdf/33/2/85/1855308/comj.2009.33.2.85.pdf
7. J. Chowdhury, "Real-time Physical Modelling for Analog Tape Machines", DAFx 2019 (Jiles-Atherton hysteresis, RK4): https://www.dafx.de/paper-archive/2019/DAFx2019_paper_3.pdf
8. Review video, "THE BEST TAPE SIMULATION?!? || U-HE Satin": https://www.youtube.com/watch?v=YzGj0infv1E
