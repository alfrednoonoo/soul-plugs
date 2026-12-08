# Soul Comp: Phase 6 sound review

Round 2 of Phase 6 (`../BRIEF.md`, "Round 2"): sound first, then performance and efficiency. Round 1 (`../comp.md`) is reused for CPU, the hot spots and the list of leaders; its items are referred to by number. Notes only: nothing here is approved or built.

The two findings that matter most:

1. **Feedback detection can't compress harder than 2:1** (§2, P6-COMP-S1). In feedback mode the ratio knob, the transfer curve and Auto make-up all assume a ratio the loop never reaches: 4:1 gives 1.75:1, ∞:1 gives 2:1. Modelled; no doc mentions it.
2. **Bass ripple, worst with Auto release** (§2, P6-COMP-S2). At the defaults, a 50 Hz tone 12 dB over threshold comes out with harmonics at −57 dB. With Auto release on it's −45 dB. A short hold (Weiss's "release delay") takes the ripple away for no CPU.

Python checks are in `comp-sound-model.py`, beside this file: Comp's default path (one-pole mean square, quadratic knee, branching follower in dB, Hold, Auto release), at 48 kHz.

## 1. What shapes the sound

In signal order. All in `plugins/comp/src/CompDsp.cpp` unless named.

| Block | What it does to the sound | Code |
|---|---|---|
| Character Pre | saturation before the compressor: Warm (soft asymmetric, lows tilted in), Bright (transistor knee, highs tilted in); the detector hears it | `:74-135`, `:787-789` |
| Detector source | main input, sidechain, mid, side, or the previous output sample (feedback) | `:791-818` |
| Detector filters and EQ | TPT SVF high-pass and low-pass, steeper cuts, six-band EQ: what the detector reacts to | `:884-886`; `fancy/dsp/Detector.h:23-31` |
| Level | one-pole mean square (RMS size, default 5 ms; 0 = peak; 0.1 ms minimum when oversampled), then dB | `:888`; `Detector.h:34-50` |
| Link | each channel moves towards the louder by Link amount | `:891-897` |
| Auto threshold | 3 s long-term level shifts the threshold | `:903-929` |
| Gain computer | quadratic knee centred on Threshold (Weird starts it at Threshold); slope `1 − 1/ratio` | `Compression.h:18-44`; `:53-56` |
| Ballistics | default: branching one-pole on the reduction in dB, Hold, Auto release (fast stage at Release/10 floored by a slow envelope), Linear release; Classic: smooth the level before the computer; Optical: speed by overshoot, two-stage release, memory | `Compression.h:46-191`; `:945-993` |
| Upward lift | own follower on the same times | `:999-1014` |
| Gain | `10^((lift − reduction)/20) × make-up`; Auto make-up = half the reduction a 0 dBFS signal would get, from the settings | `:1022-1026`; `:544-550` |
| Character Post | saturation after make-up, fixed Drive | `:1029-1030` |
| Oversampling | Off by default; at Off the fast gain aliases at −56.8 dBFS (round 1) | `:137-144` |
| Wet/Dry, output limiter | parallel mix; true-peak limiter | round 1 §1 |

## 2. Best-sounding methods

CPU is against Soul Comp at its defaults (48 kHz, 128 samples; 0.501 % at revision 1, round 1 P6-COMP-1).

| Block | Ours | Method judged best for sound | Why (who says so) | CPU against ours | Verdict | Source |
|---|---|---|---|---|---|---|
| Feedback ratio | slope `1 − 1/R` in both topologies: in feedback the static ratio is `2 − 1/R` (4:1 → 1.75:1, ∞ → 2:1, modelled) | a feedback compressor whose curve reaches the ratio it shows (slope `R − 1` in the loop), or a ratio documented as nominal | feedback is chosen for its gentler, program-dependent *timing*; a ratio capped at 2:1 is a side effect, and here the knob, curve and Auto make-up don't know it | none | **should change** (S1) | [1], [2], model |
| Bass ripple | one-pole mean square 5 ms; the gain follows each half cycle of bass; THD −57 dB at 50 Hz, 12 dB over | hold the gain before release ("release delay"), or a longer or ripple-free average | Weiss: very fast attack "may distort low frequencies"; release delay "very smooth and avoids otherwise typical 'pumping' effects". A 10-16 ms hold removes the ripple in the model | none (a counter, already there as Hold) | **should change** for Auto release (S2); **taste** as a default (S3) | [3], model |
| Auto release | fast stage at Release/10, floored by a slow envelope at Release | release chosen by the crest factor: fast after short peaks, slow for average-level changes (Weiss DS1, Kotelnikov) | the leaders known for transparent bus and mastering compression choose the release from peak against RMS; ours ripples more on bass than plain release (−45 dB against −57 dB at 50 Hz) | small: one more one-pole and a compare per sample | **should change** (S2 now; S4 with COMP-9) | [3], [4] |
| Peak and RMS | one detector, peak or RMS by RMS size | two detectors combined (Kotelnikov, Cubase, Weiss) | round 1's COMP-9, a feature there; the sound view raises it, since it's the part of the leaders praised as "transparent" | one more one-pole per sample | **should change**, priority raised (S4 = COMP-9) | [3], [4], [5] |
| Gain computer | log domain, quadratic knee to 24 dB | same (vari-mu's ratio that grows with level is a wide soft knee) | Manley Compress mode is 1.5:1 with a soft knee; vari-mu "ratio increases as the amplitude increases" | | best | [6], [7] |
| Release shape | exponential in dB, or Linear | same; Distressor's Nuke release "lets off quickly at first and then slows" is what our exponential and Auto already do | | | best | [8] |
| Harmonics and compression | Character's Drive is fixed: the harmonics don't depend on how hard Comp is working | in the hardware people praise for "grit", distortion rises with gain reduction: Distressor Dist 2 makes "mostly 2nd harmonic when compressing"; 1176 settings with ≥ 0.5 % THD were rated aggressive, and the same timing at 0 % THD less so | ours can't make a vocal get grittier only where it's squeezed | about one multiply per sample, plus a cheap drive update | **taste** (S5) | [8], [9] |
| Optical | attack by overshoot, two-stage release, memory | an opto model; ours matches the LA-2A's documented behaviour (round 1) | | | best | round 1 §4 |
| Detector high-pass | off by default (20 Hz) | engineers reach for a sidechain high-pass on bus compression so the kick doesn't pump the mix; SSL's bus compressor has one | | | fine (a setting; presets can set it, S6) | [10] |
| Oversampling | Off by default; −56.8 dBFS aliasing at fast settings | oversampling only where it's heard (fast attack on bright material) | | 4x costs about 7 × the defaults (round 1) | fine: too costly as a default | round 1 §2 |
| Styles | one engine with switches | Pro-C 3's fourteen styles, each a topology and smoothing curve ("Clean: low distortion, feedforward, program dependent"; "Classic: vintage, feedback, very program dependent"; "Mastering: as little harmonic distortion as possible") | styles were left out by choice (`enhancements.md`); most of what they do, ours can do with its switches once S1 and S2 are in, and presets can name the combinations | none | fine; presets (S6) | [11] |

**Feedback ratio (should change, S1).** The detector reads the previous output (`:791-792`, `:1034`) and the gain computer applies `slope = 1 − 1/R` (`:53-56`, `:542`) to it. In steady state the output's level over threshold `o` satisfies `o = i − S·o`, so `o = i/(1 + S)`: the ratio is `1 + S = 2 − 1/R`. The model gives 1.50 at 2:1, 1.75 at 4:1, 1.90 at 10:1 and 2.00 at ∞:1, at any level. Three things then disagree with what's heard:
- the ratio knob and the transfer curve (`CompGraphs.cpp:530` draws `1 − 1/R`);
- Auto make-up (`:550`), which adds half of a reduction the loop never reaches, so feedback with Auto make-up comes out louder;
- the manual, which promises only "a gentler, more program-dependent response" (`docs/comp-manual.md:69`).

Feedback hardware's ratios are often nominal, but a plugin that shows a number should reach it. The fix uses `S = R − 1` in the loop when feedback reads the output, so the static curve is the one drawn. ∞:1 needs a cap, for example 30:1. The loop's stability needs a check: a one-pole attack `a` with loop gain `S` is stable while `a(1 + S) < 2`. The model, at 10:1 with attack 0 and peak detection, settles with 0.75 dB of ripple and no runaway. A design note must model every attack, RMS size and oversampling factor, and cap the attack coefficient if needed. Feedback's timing, the "gentler" part, is kept.

**Bass ripple and Auto release (should change, S2).** The follower tracks the mean square of each half cycle of bass. Auto release makes it worse, because its fast stage (Release/10, 20 ms at the defaults) follows the ripple more closely (`Compression.h:107-108`). From the model, a 50 Hz sine 12 dB over threshold, at Attack 3 ms, Release 200 ms, RMS 5 ms:

| | 40 Hz | 50 Hz | 100 Hz |
|---|---|---|---|
| Defaults | −52.9 dB | −56.7 dB | −68.7 dB |
| Auto release | −40.9 dB | −44.6 dB | −56.3 dB |
| Hold 10 ms | −83.1 dB | −145 dB | −157 dB |
| Auto release + Hold 16 ms | −142 dB | −145 dB | −157 dB |

A hold as long as half the period of the lowest bass (16 ms covers 31 Hz) lets the gain sit through the dip between peaks. That's Weiss's release delay, and our Hold does it already (`Compression.h:91-103`); it's 0 by default. On release it only delays the start by the hold time. Proposal: Auto release gets a built-in hold of about 16 ms, and Hold adds to it. That's better for everyone, since Auto is the program-dependent mode and shouldn't distort bass more than the plain one. It costs nothing. P6-COMP-7, the Hilbert detector, aimed at the same ripple: a hold gets the same result for no CPU, so COMP-7 drops to low or out. Listeners judge a compressor's style more by its attack than its release [12], so starting the release 16 ms later shouldn't change the feel; the A/B will tell.

## 3. The leaders' sound

Round 1's leaders (`../comp.md` §4), plus three praised mainly for their sound. "Ours" judges sound, not features.

| Plugin | What people hear | How it's made | Ours |
|---|---|---|---|
| FabFilter Pro-C 2 / 3 | "clean", "punchy", "glue", by style | documented: each style is a topology and smoothing curve (Clean feedforward and program dependent, Classic feedback, Opto very soft knee, Mastering lowest distortion) [11]; inferred: tuned release shapes per style | worse on choice of feel out of the box; most styles are within reach with our switches after S1 and S2; presets can name them (S6) |
| UAD 1176 / CLA-76 | "aggressive", "in your face" on vocals | distortion at fast settings drives that: settings with ≥ 0.5 % THD were rated aggressive, and the same timing at 0 % THD was rated less so [9] | **worse** for that sound: Character's harmonics don't follow the compression (S5) |
| SSL G bus / Waves SSL | "glue" on the mix bus | feedforward VCA, fixed ratios, Auto release, 10 ms attack in the Auto setting [10] | equal |
| LA-2A / CLA-2A | smooth, natural levelling | opto cell: program-dependent attack, two-stage release, memory | equal (Optical) |
| Logic Compressor | seven circuit types | documented types; inferred behaviour sets | as Pro-C |
| TDR Kotelnikov | very clean, transparent bus compression | separate peak and RMS release, crest control [4] | **worse**: one detector, one release (S4) |
| Klanghelm DC1A | easy and musical | program-dependent everything | equal (Optical, Auto) |
| Ableton Glue | SSL-like glue, soft clip | documented | equal |
| Ableton / Cubase Compressor | stock, neutral | Cubase blends peak and RMS [5] | worse on the blend (S4) |
| **Weiss DS1-MK3** (sound) | the reference for transparent mastering compression | peak and RMS measured together, their ratio picks a fast or slow release; release delay; preview (lookahead) [3] | **worse**: no crest-chosen release (S4), no default release delay (S2) |
| **Empirical Labs Distressor** (sound) | "colour on demand", vocals and drums | Dist 2 makes mostly 2nd harmonic when compressing, Dist 3 adds the 3rd; Nuke's logarithmic release; Opto mode; detector high-pass [8] | **worse** on harmonics tied to compression (S5); release and opto equal |
| **Manley Variable Mu** (sound) | "velvety", warm, mastering glue | remote-cutoff tubes rebiased by the sidechain; Compress = 1.5:1 soft knee, ratio rising with level; at most about 10 dB of reduction [6], [7] | equal on the curve (wide knee, Range caps the depth); its warmth is Character Warm, not tied to the reduction (S5) |

## 4. Sound mistakes

Only those round 1 didn't list.

| Mistake | Why it matters | Ours | Source |
|---|---|---|---|
| A feedback loop driven by a feedforward ratio | the ratio shown is never reached; Auto make-up overshoots in feedback | **MISTAKE** `CompDsp.cpp:53-56` with `:791-792` (static ratio `2 − 1/R`, modelled) | [1], model |
| A program-dependent release whose fast stage follows bass ripple | Auto distorts bass more than the plain release it's meant to improve on | **MISTAKE** `Compression.h:107-108` (−45 dB against −57 dB at 50 Hz, modelled) | [3], model |
| Harmonics that ignore the compression | the "grit" of a hard-working compressor is missing, while quiet passages get the same saturation | design choice, not a bug (S5) | [8], [9] |

## 5. Proposed items

All are new-instance changes through Comp's next DSP revision (P6-CORE-1), unless they add a parameter. Each goes through section 5 of `docs/phase6.md` (A/B, then blind ABX).

**P6-COMP-S1. Feedback reaches the ratio shown.** Better for everyone. Priority: high. Effort: M (a stability model first). CPU: none. No parameter. In feedback mode the loop uses slope `R − 1` (∞ capped, for example at 30:1), and the attack coefficient is capped where the loop would ring. Auto make-up and the transfer curve then agree with what's heard. A/B: a drum bus and a vocal at 4:1 and 10:1, threshold for 6 dB of reduction, Attack 3 ms, Release 200 ms, feedback on, Auto make-up on; levels matched by FancyBench. Test: the static ratio within 2 % of the knob from 1.5:1 to 20:1 on a steady sine; no runaway at Attack 0, RMS 0, every oversampling factor.

**P6-COMP-S2. Auto release holds through bass ripple.** Better for everyone. Priority: high. Effort: S. CPU: none (Hold's counter). No parameter. With Auto release on, both release stages wait at least 16 ms after the last rise (Hold, if longer, wins). A/B: bass guitar and a full mix with a 40-60 Hz kick, 6-10 dB of reduction, Auto release on, at the defaults otherwise. Test: 40, 50 and 100 Hz sines 12 dB over, Auto release: THD under −80 dB (−41 to −56 dB today); a drum hit's release starts 16 ms later and is otherwise unchanged.

**P6-COMP-S3. A Hold of 10 ms as the default for new instances.** Taste. Priority: low. Effort: S. CPU: none. Changes a default, not the parameter list: approval needed. It removes the default's bass ripple (−57 to −145 dB at 50 Hz in the model) and delays every release by 10 ms. A/B as S2 with Auto off, plus a snare at Attack 3 ms, Release 80 ms to hear whether the late release is heard.

**P6-COMP-S4. Crest-chosen release (COMP-9, raised to medium).** Better for everyone if built into Auto release; taste as a separate detector blend. Priority: medium. Effort: M. CPU: about one one-pole and a compare per sample, under 5 % of the defaults. As Weiss: peak and RMS levels are both measured, and when the peak stands well above the RMS (a short transient) the fast release applies, otherwise the slow one. Round 1's COMP-9 stays the parameter form (a peak/RMS blend). Model in Python first. A/B: a mix bus, 2-4 dB of reduction, 2:1, Auto release, against today's Auto.

**P6-COMP-S5. Character that follows the compression.** Taste. Priority: medium. Effort: S to M. Needs a parameter (approval): "Drive follows GR", 0 to 100 %, default 0, so old projects and new defaults are unchanged. Drive becomes `Drive + amount × reduction` in dB, smoothed by the gain's own follower, so the harmonics grow only where Comp squeezes, as in a Distressor or a hard-driven 1176. CPU: one add, plus a drive gain update per sample while the reduction moves (an `exp2` approximation, or the linear gain the reduction already computes, `:1022`): under 10 % of the defaults while Character is on, nothing while it's off. A/B: a lead vocal at 4:1, 8-10 dB of reduction, Attack 1 ms, Release 100 ms, Character Warm Post 6 dB, with the follow amount at 0 and 100 % at matched loudness.

**P6-COMP-S6. Factory presets named for the leaders' behaviours.** Taste. Priority: low. Effort: S. CPU: none. No parameter. After S1 and S2: "Clean bus" (feedforward, Auto release, 2:1, highpass 90 Hz), "Feedback glue" (feedback, 3:1, soft knee 12 dB), "Opto vocal" (Optical, 3:1), "Grit vocal" (Attack 0.5 ms, Release 60 ms, 8:1, Character Bright Post with S5's follow). The names describe behaviour, not hardware. A/B isn't needed; the user listens in REAPER.

**Changes to round 1's items from the sound view.**
- COMP-7 (Hilbert detector) drops to low or out: S2 and S3 get the same ripple-free bass for no CPU.
- COMP-9 becomes S4's parameter form, raised to medium.
- COMP-5 (feedback before make-up) stays as built; S1 completes it.

## 7. The user's review (8 December 2026)

All six approved: S1, S2, S3 (Hold 10 ms as the new-instance default), S4 (the crest-chosen release in Auto), S5 ("Drive follows GR", a new parameter, default 0) and S6 (the presets, after S1 and S2). Each still gets its design note first, and the sound changes go through section 5's A/B and ABX.

## 6. Sources

1. D. Giannoulis, M. Massberg, J. D. Reiss, "Digital Dynamic Range Compressor Design: A Tutorial and Analysis", JAES 60(6), 2012 (feedforward and feedback designs): https://www.eecs.qmul.ac.uk/~josh/documents/2012/GiannoulisMassbergReiss-dynamicrangecompression-JAES2012.pdf
2. Z&H Designs, "Feedforward vs Feedback: How Sidechain Topology Shapes Sound" (feedback changes the ratio behaviour and timing): https://zhdesigns.audio/blogs/blog/feedforward-vs-feedback
3. Softube, Weiss DS1-MK3 manual (Attack and Preview; Release and Average; Release Delay; Soft-knee): https://www.softube.com/us/user-manuals/weiss-ds1-mk3
4. Tokyo Dawn Records, TDR Kotelnikov: https://www.tokyodawn.net/tdr-kotelnikov/
5. Steinberg, Cubase Compressor (Analysis, peak/RMS): https://www.steinberg.help/r/cubase-pro/13.0/en/cubase_plug_in_reference/topics/dynamics/compressor_r.html
6. Universal Audio, Manley Variable Mu manual (Compress 1.5:1 soft knee; at most about 10 dB): https://help.uaudio.com/hc/en-us/articles/18737967080340-Manley-Variable-Mu-Manual
7. Pulsar Audio, "Variable Mu Compression: How it Works" (ratio increases with input level): https://pulsar.audio/blog/variable-mu-compression-how-it-works-and-when-to-use-it/
8. Universal Audio, Empirical Labs EL8 Distressor manual (Dist 2 and Dist 3 harmonics when compressing; Nuke's logarithmic release; Opto mode): https://help.uaudio.com/hc/en-us/articles/18741515014676-Empirical-Labs-EL8-Distressor-Manual
9. A. Moore, "Dynamic Range Compression and the Semantic Descriptor Aggressive", Applied Sciences 10(7), 2350, 2020 (distortion, not timing, drives "aggressive"; ≥ 0.5 % THD): https://www.mdpi.com/2076-3417/10/7/2350
10. Solid State Logic, The Bus user guide (release 0.1-1.2 s and Auto; Auto setting 10 ms attack): https://solidstatelogic.com/assets/uploads/downloads/The_Bus_User_Guide_1.1.pdf
11. FabFilter, Pro-C 3 help, Style and character: https://www.fabfilter.com/help/pro-c/using/styleandcharacter
12. G. Bromham, D. Moffat, M. Barthet, G. Fazekas, "The impact of compressor ballistics on the perceived style of music", AES 145th Convention, 2018 (attack matters more than release to perceived style): https://www.academia.edu/81148768/The_Impact_of_Compressor_Ballistics_on_the_Perceived_Style_of_Music
