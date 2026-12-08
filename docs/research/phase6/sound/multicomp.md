# Soul MultiComp: Phase 6 sound review

Round 2 of Phase 6 (`../BRIEF.md`, "Round 2"): sound first, then performance and efficiency. Round 1 (`../multicomp.md`) is reused for CPU, the hot spots and the list of leaders; its items are referred to by number. MultiComp's gain computer and follower are Soul Comp's (`fancy/dsp/Compression.h`), so `comp.md` in this folder applies too. Notes only: nothing here is approved or built.

The three findings that matter most:

1. **Every band has the same timing, and the bass band distorts most** (§2, P6-MULTICOMP-S1). All bands default to Attack 10 ms, Release 120 ms, RMS 5 ms with Auto release on. Band 1 (up to 120 Hz) follows each half cycle of the bass: at 6 dB of reduction a 40 Hz tone comes out with −47 dB of THD. With the factory "Multiband Limiter" preset it's **−23 dB (7 %)**. A hold of half the period of the band's lower edge (16 ms for band 1, 4 ms for band 2) brings both under −120 dB, for no CPU.
2. **Linear phase rings long before transients in the high bands** (§2, S2). Every crossover uses the same 4095-tap filter, so the 6 kHz split is nearly a brick wall (a 75 Hz-wide transition) and rings for about 12 ms before a hi-hat when the top band is 6 dB down. A transition that scales with the crossover cuts that to under 1 ms and saves about 40 % of the convolution work.
3. **The idle default isn't neutral.** The default LR 24 split delays the bass by 4.4-5 ms even when nothing compresses. Pro-MB's default is its Dynamic Phase mode, and ours, Dynamic phase, passes the input bit for bit when idle (S3, taste).

Python checks are in `multicomp-sound-model.py`, beside this file: MultiComp's band path (one-pole mean square, quadratic knee, branching follower with Auto release and Hold), the linear-phase low-pass as `LinearCrossover::design` builds it, and the LR 24 all-pass sum, at 48 kHz.

## 1. What shapes the sound

In signal order. `plugins/multicomp/src/` unless named.

| Block | What it does to the sound | Code |
|---|---|---|
| Split | LR 24 (default) or LR 48 per crossover: a minimum-phase split whose sum is an all-pass. Linear phase: a 4095-tap Kaiser sinc per crossover, bands as differences. Dynamic phase: no split for the audio; band gains become a cascade of shelves | `MultiCompProcessor.cpp:131-135`; `fancy-core/include/fancy/dsp/MinPhaseCrossover.h:110-172`; `fancy-core/src/LinearCrossover.cpp:140-196`; `ShelfCascade.h:155-185` |
| Crossover defaults | 120 Hz, 1.2 kHz, 6 kHz (4 bands) | `MultiCompProcessor.cpp:77` |
| Detector | per band: lookahead, detector EQ, then one-pole mean square (RMS size, default 5 ms); the louder channel, or the band's M/S/L/R channel | `MultiCompDsp.cpp:666-726` |
| Gain computer | quadratic knee (default 6 dB), slope `1 − 1/R` (default 2:1) | `MultiCompDsp.cpp:80`, `:283`; `Compression.h:18-44` |
| Ballistics | branching follower in dB; Auto release **on by default** (fast stage at Release/10, floored by a slow one); Attack 10 ms, Release 120 ms on every band; no Hold | `MultiCompProcessor.cpp:105-107`, `:117`; `MultiCompDsp.cpp:306`; `Compression.h:89-118` |
| Feedback detect | the detector reads the band's previous output | `MultiCompDsp.cpp:755-756`, `:909` |
| Upward | its own follower on the same times | `MultiCompDsp.cpp:736-756` |
| Wet/Dry, output limiter | parallel mix in phase with the split; true-peak limiter | round 1 §1 |

## 2. Best-sounding methods

CPU is against Soul Comp at its defaults (48 kHz, 128 samples; 0.501 %, round 1 P6-COMP-1), or against MultiComp's own rows (round 1 §1, P6-MULTICOMP-1).

| Block | Ours | Method judged best for sound | Why (who says so) | CPU against ours | Verdict | Source |
|---|---|---|---|---|---|---|
| Timing per band | the same Attack, Release, RMS and Auto release on every band; the bass band follows its own waveform (−47 dB THD at 40 Hz, 6 dB of reduction; −23 dB with the Multiband Limiter preset) | times that depend on where the band sits: Pro-MB's attack and release "depend on the placement of the band in the frequency spectrum"; Waves LinMB's defaults scale "in relation to their band's wavelength"; engineers set slower times for low bands | low bands carry slow waveforms; a detector as fast as the waveform turns compression into distortion | none for a hold (S1); none for defaults (S5) | **should change** (S1); **taste** for the defaults (S5) | [1], [2], [4], [5], model |
| Linear-phase split | 4095 taps at every crossover; the transition is 75 Hz wide wherever the crossover is | a transition that scales with the crossover: short filters at high crossovers, long ones only where the bass needs them | pre-ringing is weakly masked, worst on transients; latency and pre-ring "scale together" | less: about −40 % of the convolution work at the default crossovers | **should change** (S2) | [3], [6], model |
| Low linear-phase crossover | 120 Hz: a kick's pre-echo at −28 dB 5-20 ms ahead when band 1 is 6 dB down | none removes it without losing the low band's separation; Pro-MB calls pre-ringing "an inevitable side-effect" | | | fine; the manual should say when to use Linear (S3) | [3], model |
| Idle colour | default LR 24: the sum is an all-pass, 4.4-5.0 ms of group delay below 120 Hz, 2.1 ms at 200 Hz, under 0.75 ms above 500 Hz, compressing or not | Dynamic Phase as the default (Pro-MB): "by far the most transparent mode", flat when idle, phase only while a band acts | about 2 ms is the usual audibility figure at middle frequencies; ours is twice that in the bass | Dynamic phase's cost isn't measured; its design target is under 1.3 × LR 24 | **taste** (S3) | [3], [9], model |
| Steep minimum phase | LR 48 per crossover available | Pro-MB: with higher slopes "these phase effects will become very apparent and often unpleasant" | | | fine (a choice; LR 24 stays the LR default) | [3] |
| Feedback ratio | slope `1 − 1/R` read from the output: the static ratio is `2 − 1/R` (as Comp, `comp.md` S1) | the ratio shown is the ratio heard | | none | **should change** (S4 = COMP-S1) | `comp.md` |
| Peak against RMS | one detector per band | TC's System 6000 MD3 adds a Crest setting: the compressor responds to RMS and to peaks a set number of dB above it | its reviewers hear it as "smooth" and transparent | one one-pole per band | **taste** (S6, the per-band form of COMP-S4) | [7] |
| Masking between bands | each band's threshold is fixed | LinMB's Adaptive: a band's threshold rises with the energy in the band below, since loud lows mask the highs | Waves calls it the most transparent behaviour; it's off by default there | one add per band per sample (the band below's level is already computed) | **taste** (S7) | [2] |
| Release character | Auto release (fast then slow) | LinMB's ARC plus Opto (slower near 0 dB) or Electro (slower above 3 dB of reduction, "minimizes distortion"); SMC 2B's opto bands | | | fine; Comp's Optical follower could be a band choice (S8) | [2], [8] |

**Bass ripple (should change, S1).** From the model, a sine 12 dB over threshold at MultiComp's defaults (2:1, so about 6 dB of reduction):

| THD | 40 Hz | 50 Hz | 80 Hz | 150 Hz (band 2) |
|---|---|---|---|---|
| Defaults (Auto release on) | −46.8 dB | −50.5 dB | −58.5 dB | −69.3 dB |
| Auto release off | −54.4 dB | −58.1 dB | −66.2 dB | −77.1 dB |
| RMS size 20 ms | −58.5 dB | −62.3 dB | −70.4 dB | −81.3 dB |
| Hold at the band's edge (16 ms, 4.2 ms) | −124.6 dB | −128.0 dB | −135.5 dB | −145.7 dB |
| Multiband Limiter preset (∞:1, Attack 0, RMS 0), 6 dB over, today | −23.3 dB | −24.4 dB | −27.0 dB | |
| the same with the 16 ms hold | −157 dB | −161 dB | −170 dB | |

A hold as long as half the period of the lowest frequency a band carries lets the gain sit through the dip between peaks (Weiss's "release delay", `comp.md` [3]). MultiComp knows each band's range, so the hold can follow it: half the period of the band's lower crossover, with 31 Hz as band 1's floor (16 ms). Band 2 at the defaults gets 4.2 ms, band 4 under 0.1 ms, so the high bands' release isn't delayed. Hold already exists in the shared follower (`Compression.h:69-103`, `Ballistics::setHold`); MultiComp never sets it. The release starts at most 16 ms later on band 1: in the model, 50 ms after a burst the gain is within 0.5 dB of today's.

**Linear phase (should change, S2).** `LinearCrossover::design` windows a sinc with one Kaiser length (4095, β 10.06) at every crossover (`LinearCrossover.cpp:164-176`). Its transition, about 75 Hz wide, is what the 120 Hz split needs. At 1.2 kHz and 6 kHz it is a near brick wall that rings for many cycles, and half of that ringing comes before the transient. From the model, a hi-hat with the band above the crossover 6 dB down (a compressed top band):

| Crossover | Filter | Pre-echo 1-5 ms ahead | 5-20 ms ahead | Above −60 dB from |
|---|---|---|---|---|
| 6 kHz | today, 4095 taps | −43.0 dB | −51.3 dB | 11.6 ms before |
| 6 kHz | transition 0.5 × crossover, 105 taps | −76.0 dB | none | 0.8 ms before |
| 1.2 kHz | today | −55.6 dB | −69.8 dB | 1.5 ms before |
| 1.2 kHz | 515 taps | −58.0 dB | −120 dB | 1.1 ms before |
| 120 Hz (kick, band 1 at −6 dB) | today, and the same (4095 is the cap) | −19.1 dB | −27.8 dB | 26 ms before |

The bands still sum to a delayed impulse exactly, as long as every low-pass is centred on the same tap. A transition from 0.75 to 1.25 × the crossover is still steeper than LR 48 one octave out. Shorter filters also empty partitions. Today each band costs 8 partitions of multiply-adds (round 1 §1, row 3). At the default crossovers the bands would need 8, 8, 2 and 1, so 19 instead of 32, if the convolver skips empty partitions. The 120 Hz split can't be helped this way. The manual should say that Linear suits gentle mastering settings, and Dynamic phase suits drums.

## 3. The leaders' sound

Round 1's leaders (`../multicomp.md` §4), plus two praised mainly for their sound. "Ours" judges sound, not features.

| Plugin | What people hear | How it's made | Ours |
|---|---|---|---|
| FabFilter Pro-MB | transparent, the default choice for mixing and mastering | documented: Dynamic Phase is the default, "flat/linear phase response when no gain processing is applied"; attack and release are percentages because the real times depend on the program and the band's place in the spectrum [1], [3], and the product page calls them "highly program- and frequency-dependent" [10] | **worse** at the defaults: LR 24 colours when idle (S3), and the times don't follow the band (S1, S5). Equal once Dynamic phase is chosen |
| Waves C6 / LinMB | "transparent" mastering multiband (LinMB) | documented: defaults scaled to each band's wavelength; ARC; Opto or Electro release; Adaptive de-masking; linear-phase crossovers [2] | **worse** on band timing (S1, S5); **missing** Adaptive (S7) and the release characters (S8); equal on linear phase after S2 |
| iZotope Ozone / Neutron | round 1; no sound source fetched in this round | | not judged |
| Xfer OTT / Ableton Multiband Dynamics | the loud, bright "OTT sound" | upward and downward per band | equal (Upward, Depth) |
| LSP Multiband Compressor | clean | Classic and Modern (shelves) modes | equal |
| TDR Nova | clean dynamic EQ | per-band times; users set slower times for low bands [5] | equal; as a dynamic EQ it's Soul EQ's |
| **TC Electronic System 6000 MD3** (sound) | "smooth", "designed for transparency rather than to add character" | three bands; RMS or peak sensing plus Crest (RMS and peaks a set dB above it); M/S; lookahead [7] | equal on M/S and lookahead; **worse** on Crest (S6) |
| **Tube-Tech SMC 2B** (Softube) (sound) | "tube squish", "feels like a hardware compressor", for any source | three optical stereo compressors after valve crossovers [8] | **missing**: our bands are clean, with no optical behaviour (S8); colour belongs to Soul Sature in a chain |

## 4. Sound mistakes

Only those round 1 didn't list.

| Mistake | Why it matters | Ours | Source |
|---|---|---|---|
| The same fast detector and Auto release on the bass band as on the top band | the bass band's gain follows the bass waveform: −47 dB THD at the defaults, −23 dB with the Multiband Limiter preset | **MISTAKE** `MultiCompProcessor.cpp:105-107`, `:117`; no hold (`MultiCompDsp.cpp:306`) | [1], [2], [5], model |
| One FIR length for every linear-phase crossover | high crossovers become brick walls that pre-ring for over 10 ms before transients | **MISTAKE** `LinearCrossover.cpp:164-176` | [3], [6], model |
| A feedback loop driven by a feedforward ratio | shared with Comp: the ratio shown is never reached | **MISTAKE** `MultiCompDsp.cpp:80` with `:755-756` | `comp.md` S1 |

## 5. Proposed items

All are new-instance changes through MultiComp's next DSP revision (revision 2; P6-CORE-1), unless they add a parameter or change a default. Each goes through section 5 of `docs/phase6.md` (A/B, then blind ABX).

**P6-MULTICOMP-S1. Each band holds through its own lowest cycle.** Better for everyone. Priority: high. Effort: S. CPU: none (Hold's counter; the hold is set only when a crossover moves). No parameter. With Auto release on (the default), a band's follower holds for half the period of its lower crossover (band 1: 31 Hz, so 16 ms). The model tests plain release too, so the A/B can decide whether it also gets the hold. Shares the follower with COMP-S2, which uses a flat 16 ms. A/B: a bass guitar and a full mix with a 40-60 Hz kick, band 1 at 6 dB of reduction, at the defaults otherwise; and the Multiband Limiter preset on a mix with an 808. Test: 40, 50 and 80 Hz sines 12 dB over band 1's threshold, THD under −100 dB (−47 to −59 dB today); the Multiband Limiter preset, under −100 dB (−23 dB today); band 4's release unchanged within 0.1 ms.

**P6-MULTICOMP-S2. Linear phase: the transition scales with the crossover.** Better for everyone. Priority: medium. Effort: M; best built into step 4's convolution engine with P6-MULTICOMP-7 and -8 (P6-CORE-3), so `LinearCrossover` is rewritten once. CPU: lower, 19 partitions instead of 32 at the default crossovers (about −40 % of the multiply-adds), if empty partitions are skipped. Each low-pass gets the Kaiser length for a transition of half its crossover (capped at 4095, centred at today's latency, which is unchanged). A/B: a drum loop with open hi-hats and the Master Linear preset on a mix, band 4 at 6 dB of reduction; the bands summed with no gain change must still null. Test: hi-hat with band 4 at −6 dB, pre-echo 5-20 ms ahead under −100 dB (−51 dB today); sum within 1e-6 of a delayed impulse; band 1's response unchanged.

**P6-MULTICOMP-S3. Dynamic phase as the default for new instances.** Taste. Priority: medium. Effort: S, plus a CPU measurement (§0.4) of Dynamic phase against LR 24, which was never recorded. Changes a default, not the parameter list: approval needed. Saved projects keep their stored crossover. Idle, the output is the input bit for bit (`docs/multicomp.md`, Dynamic phase test 2), where LR 24 delays the bass by 4.4-5 ms. Band shapes differ from LR 24 by up to 0.5 dB, and Solo and Mute blend to LR 24 while in use. The manual gets one line on when each crossover suits (S2's text). The Master Linear preset could move to Dynamic phase too; that's the user's call. A/B: a drum bus and a mix, idle and at 3 dB of reduction on band 1, LR 24 against Dynamic phase.

**P6-MULTICOMP-S4. Feedback reaches the ratio shown (with COMP-S1).** Better for everyone. Priority: medium (Feedback is off by default). Effort: S once COMP-S1's stability model is done. CPU: none. MultiComp's band uses COMP-S1's loop slope `R − 1` and attack cap. A/B as COMP-S1, on a drum bus with band 1 and band 3 in Feedback at 4:1.

**P6-MULTICOMP-S5. Default times that follow the band.** Taste. Priority: low. Effort: S. CPU: none. Changes defaults: approval needed. As LinMB's defaults and common practice [2], [5]: band 1 Attack 20 ms, Release 200 ms; band 2 as today (10, 120); band 3 5 and 100 ms; band 4 2 and 60 ms; bands 5 to 8 as band 4. They only matter once a threshold is lowered, since the default threshold is 0 dB. A/B: a mix at −20 dB thresholds, 2:1, today's equal times against these.

**P6-MULTICOMP-S6. Crest per band (COMP-S4's parameter form).** Taste. Priority: low. Effort: M. Needs a parameter (approval); default off. CPU: one one-pole per band, about 2 % of MultiComp at 4 bands. As MD3's Crest: the band also reacts to peaks a set number of dB above its RMS [7]. A/B: a drum bus, 2-4 dB of reduction, Crest 12 dB against off.

**P6-MULTICOMP-S7. Adaptive thresholds (de-masking).** Taste. Priority: low. Effort: S to M. Needs a parameter (approval); default off. CPU: one add per band per sample. A band's threshold rises with the level of the band below, as LinMB's Adaptive [2]. A/B: a full mix with a loud bass line, bands 2 and 3 compressing, Adaptive on against off.

**P6-MULTICOMP-S8. Optical behaviour per band.** Taste. Priority: low. Effort: S (Comp's `OpticalFollower` is shared). Needs a parameter (approval): a per-band choice, default Normal. CPU: about Comp's Optical cost per band. The nearest we get to the SMC 2B's opto bands and LinMB's Opto release [2], [8]. A/B: a vocal and a mix bus, 3-6 dB of reduction, Normal against Optical.

**Changes to round 1's items from the sound view.**
- P6-MULTICOMP-10 (the Hilbert detector for low bands) goes out: S1 gets ripple-free bass for no CPU.
- P6-MULTICOMP-7 and -8 (step 4) take S2 with them.
- P6-MULTICOMP-12 (oversampling) stays low: aliasing measured at −140 dB relative at 5 and 10 kHz (`docs/research/bench-2026-11-17.md`).
- P6-MULTICOMP-9 (Feedback before Gain, built) stays; S4 completes it.

## 7. The user's review (8 December 2026)

All eight approved: S1 (hold per band), S2 (scaled linear phase, with step 4), S4 (feedback ratio, with COMP-S1), and the taste items S3 (Dynamic phase as the new-instance default, its CPU measured first), S5 (per-band default times), S6 (Crest), S7 (Adaptive) and S8 (Optical per band). Each gets its design note first; the sound changes go through section 5's A/B and ABX.

## 6. Sources

1. FabFilter, Pro-MB help, basic band controls (attack and release depend on the placement of the band in the spectrum): https://www.fabfilter.com/help/pro-mb/using/basicbandcontrols
2. Waves, Linear-Phase MultiBand user guide (defaults scaled to each band's wavelength; ARC; Opto and Electro; Adaptive): https://manuals.plus/waves/linmb-linear-phase-multiband-software-audio-processor-manual
3. FabFilter, Pro-MB help, processing mode (Dynamic Phase default; steep minimum phase "often unpleasant"; linear-phase pre-ringing inevitable): https://www.fabfilter.com/help/pro-mb/using/processingmode
4. Weiss release delay, via `comp.md` [3] in this folder: https://www.softube.com/us/user-manuals/weiss-ds1-mk3
5. Anti Logic Berlin, "Attack and Release times in Dynamic EQ & Multiband Compressors" (slower times for low bands, with figures): https://www.antilogicberlin.com/post/attack-and-release-times-in-dynamic-eq-multiband-compressors
6. SoundGym, "Your Linear Phase EQ Rings Before the Drum Hits" (backward masking is weak; worse at low frequencies and on transients; latency and pre-ring scale together): https://www.soundgym.co/blog/item?id=linear-phase-eq-pre-ringing
7. Sound On Sound, TC Electronic MD3 review (Crest; "smooth"; transparency rather than character): https://www.soundonsound.com/reviews/tc-electronic-md3
8. Happy Mag, Softube Tube-Tech SMC 2B review (three optical compressors, valve crossovers): https://happymag.tv/softube-tube-tech-smc-2b/
9. "Audibility of Loudspeaker Group-Delay Characteristics" (mean threshold about 2 ms at middle frequencies, as quoted in the abstract page; not read in full): https://www.researchgate.net/publication/327859656_Audibility_of_Loudspeaker_Group-Delay_Characteristics
10. FabFilter, Pro-MB product page ("intelligent, highly program- and frequency-dependent attack and release"): https://www.fabfilter.com/products/pro-mb-multiband-compressor-plug-in
