# Soul Chorus: Phase 6 sound review

Round 2 of Phase 6 (`../BRIEF.md`, "Round 2"): sound first, then performance and efficiency. Round 1 (`../chorus.md`) is reused for CPU, the hot spots and the list of leaders; its items are referred to by number. Notes only: nothing here is approved or built.

The findings that matter most:

1. **Doubler's drift goes back in tune once a cycle.** The smooth random LFO joins random points with a smoothstep, whose slope is zero at every point. The pitch is the delay's slope, so it passes through zero at every point, Rate times a second, and peaks halfway between: 25 % of the pitch's movement repeats every cycle, and at the points it sits at 0.07 of its rms. A Catmull-Rom curve through the same points keeps the pitch moving through them (0.40 of rms) and halves the repeating part (S1). This is the Doubler mode and the Smooth random shape.
2. **Age at its default of 25 % already distorts loud parts.** The voices add up before the curve, and at drive 1.75 the wet reaches 1 % THD at −14 dBFS and 2-4 % at −6 dBFS input. The Juno-60's chorus, which Age's name points to, has no compander and does distort when driven [1], so this isn't wrong; but it's on in every new instance. A gentler drive at low Age, same at 100 %, is the taste item (S2). Round 1's aliasing item (P6-CHORUS-5) matters less than the amount: at the defaults, High cut (9 kHz) sits before the curve.
3. **Flange sweeps unevenly.** The delay moves as a sine, so the first notch spends 54 % of the time below 256 Hz and 11 % above 2 kHz. A sweep even in log delay gives each octave 10-21 % (S3, taste).

The model is `chorus-sound-model.py`, beside this file.

## 1. What shapes the sound

In signal order. `plugins/chorus/src/ChorusDsp.cpp` unless named.

| Block | What it does to the sound | Code |
|---|---|---|
| Delay lines | one stereo pair, the input plus Feedback written in | `:515-527` |
| LFOs | sine, triangle or smooth random (smoothstep between hashed points); Ensemble adds a sine at 6.7 × Rate, 7 % deep; Dimension runs left and right in opposite directions; Doubler always uses smooth random | `:116-158` |
| Voice spread | each voice's LFO offset by Spread × v / Voices of a cycle; right channel by LFO phase | `ChorusDsp.h:86`, `:444-462` |
| Sweep | `Delay + min(Depth × 5 ms, 0.95 × Delay) × lfo`; Flange maps Delay to 0.3-10 ms and sweeps Depth × centre | `:89-112` |
| Read | 4-point Hermite, at least 3 samples back | `:274-292`, `:481` |
| Pan and sum | per voice, mid/side narrowing by Width and an equal-power pan; sum × 1/√Voices | `:485-510`, `:562` |
| Feedback | gain-weighted mean of the voices, 5 Hz DC block, into the lines | `:515-527` |
| Wet tone | Low cut (150 Hz) and High cut (9 kHz), 12 dB/oct, then Age: `tanh(drive x)/drive` with drive 1 + 3 × Age, a low-pass 18 → 5 kHz, LCG hiss −90 → −70 dBFS | `:530-592`, `:262-272` |
| Keep bass mono | the wet's side high-passed at Low cut | `:595-607` |
| Ducking, mix | fixed −24 dB threshold, 24 dB depth; Wet −3 dB, Dry 0 dB | `:610-666` |

## 2. Best-sounding methods

Numbers from the model (48 kHz, the defaults: Ensemble, 3 voices, Rate 0.8 Hz, Depth 45 %, Delay 7 ms, Spread 60 %, Age 25 %).

**Age's distortion in the wet** (Low cut included; the output, with the dry at 0 dB, has it about 5 dB lower):

| Tone | Wet against input | THD at −18 dBFS | −12 dBFS | −6 dBFS | −6 dBFS at Age 10 % |
|---|---|---|---|---|---|
| 200 Hz | −2.9 dB (peaks +1.4) | 0.21 % | 0.81 % | 3.0 % | 1.7 % |
| 1 kHz | −4.8 dB (peaks +2.5) | 0.13 % | 0.53 % | 2.0 % | 1.1 % |
| 3 kHz | −1.6 dB (peaks +2.9) | 0.28 % | 1.08 % | 3.9 % | 2.3 % |

**Smooth random's pitch** (the delay's slope): smoothstep, ours: |pitch| at the points 0.07 × rms, mid-cycle 1.12 × rms, 14.4 % of the time under a tenth of rms, 25 % of its variance the same every cycle. Catmull-Rom through the same points: 0.40, 1.04, 8.4 %, 12 %.

**Flange's first notch** (Delay 7 ms → centre 2.2 ms, Depth 100 %, 115 Hz to 4.5 kHz), share of time per octave from 64 Hz up: linear in delay (ours) 21, 33, 16, 11, 8, 8, 3 %; linear in log delay 11, 20, 13, 12, 13, 21, 10 %.

**Hermite read's loss** at 48 kHz, averaged over the fraction (and its swing as the fraction moves): 10 kHz −0.27 dB (0.53), 15 kHz −1.16 dB (2.5), 18 kHz −2.1 dB (5.3). Linear would be −1.24 dB (2.0) at 10 kHz.

CPU against Soul Chorus's own (round 1: 1.15x Comp at the defaults) or Soul Comp at its defaults.

| Block | Ours | Method judged best for sound | Why (who says so) | CPU against ours | Verdict | Source |
|---|---|---|---|---|---|---|
| Read | Hermite | Hermite or better | the loss and its swing at the top are under High cut's 9 kHz and Age's low-pass at the defaults; only a bright, Age-0, High-cut-off setting shows the 15-18 kHz swing | | best | [2], model |
| Sine and triangle LFOs | per voice, segments of 8 samples | same; the Juno's chorus is one triangle LFO with the right line inverted [1] | Juno I is settable: Classic, 1 voice, Triangle, LFO phase 180°, Delay 3.5 ms, Depth 37 %, Rate 0.51 Hz (its delays 1.66-5.35 ms [1]) | | best | [1] |
| Smooth random (Doubler) | smoothstep between random points: the pitch stops at every point | a curve with a continuous, non-zero slope through the points (Catmull-Rom), or low-passed noise | a double take drifts; it doesn't come back in tune on a beat. SOS on ADT: "the subtle pitch and timing differences are the key" [3] | 2 more hashes per evaluation: estimate +0.01x Comp at 6 voices | **should change** (S1) | [3], model |
| Ensemble | Rate plus 7 % at 6.7 × Rate | same family as the string machines' slow and fast LFOs | | | best | round 1 |
| Spread | offsets Spread × v / N cycles; the default 60 % leaves the voices' mean delay moving at 54 % of one voice's | offsets spread over the whole cycle (100 %): the mean stays still, so the centre doesn't wobble in mono | Dimension-style choruses are prized for width "with little wobble" (`docs/chorus.md`) | none | taste (S5) | model |
| Age's saturation | `tanh` at drive 1 + 3 × Age: 1.75 at the default | a BBD with no compander distorts when driven [1]; a mixing chorus is usually wanted clean at its default | the Juno's character is mostly its filtering and noise, with distortion only "if the input signal is high" [1] | none (a different drive curve) | taste (S2) | [1], model |
| Age's filter | fixed low-pass 18 → 5 kHz | a BBD's fixed anti-alias and reconstruction filters | at chorus delays a BBD clocks fast (the Juno's about 70 kHz [1]), so its clock-tied band limit is above the fixed filters: the fixed filter is the audible part | | best; lowers round 1's P6-CHORUS-4 (below) | [1] |
| Flange sweep | sine in delay: lingers low, rushes the top | an even sweep, linear in log delay, or a choice | JOS: the notches are uniformly spaced at 1/delay, so a sine in delay is uneven in pitch [4] | one `exp2` per voice and channel per 8 samples: negligible | taste (S3) | [4], model |
| Doubler's delay | the Delay knob, 7 ms by default and in the Vocal double preset | longer offsets for a double: ADT units offer −15 to +40 ms of lag [5] | at 7 ms the copy combs at 143 Hz spacing, a chorus colour rather than a second take | none | **should change** (S4, preset only) | [5] |
| Feedback, ducking, bass mono | as round 1 | same | Dimension D emulations keep the chorus off the bass [1] | | best | |

## 3. The leaders' sound

Round 1's leaders (`../chorus.md` §4), plus two praised for their sound. "Ours" judges sound.

| Plugin | What people hear | How it's made | Ours |
|---|---|---|---|
| Arturia Chorus JUN-6, TAL-Chorus-LX | the Juno's chorus: warm, wide, a little hiss; TAL "a wonderful free Juno-inspired chorus" [6] | one triangle LFO, two BBD lines, right inverted, 1.66-5.35 ms, no compander, a 12 dB filter before the BBD [1] | **equal**: settable in Classic (§2); Age adds the filter and hiss. No factory preset sets it up |
| Arturia Dimension-D, Dimension D emulations | "excellent" [7]; "a more hollow, wider sound" than CE-1 [8] | opposite LFOs, half depth, chorus kept off the bass [1] | **equal** (Dimension mode, Keep bass mono) |
| NI Choral, Logic Ensemble, Ableton Chorus-Ensemble, Kilohearts Chorus | stock and flexible | documented (round 1) | equal; Doubler **worse** until S1 |
| **UAD Boss CE-1** (sound) | "easily my favorite chorus" [8]; a warm, mid-forward chorus with a preamp | a model of the CE-1: BBD chorus with its preamp's drive (vendor) | **different**: no preamp stage; Age's drive is the nearest. S2 keeps the drive available at high Age |
| **Softube Fix Doubler** (sound) | named for "nice sounding presets" among doublers [9] | a doubler with pitch and time variation (vendor) | **worse** on Doubler until S1 and S4 |

## 4. Sound mistakes

Only those round 1 didn't list.

| Mistake | Why it matters | Ours | Source |
|---|---|---|---|
| Random LFO with zero slope at each point | the pitch returns to zero once a cycle: a regular pulse inside "random" drift | **MISTAKE** `ChorusDsp.cpp:124-130` | model |
| A doubler at chorus delays | combs at 7 ms colour the voice instead of doubling it | **MISTAKE** (preset) `ChorusProcessor.cpp:122` keeps Delay at 7 ms | [5], model |
| Saturation on by default in a modulation effect | every new instance adds 0.5-1 % THD at −12 dBFS to the wet | taste: Age 25 % (`ChorusDsp.h:48`, `ChorusDsp.cpp:553-582`) | [1], model |

## 5. Proposed items

All are new-instance changes through Chorus's next DSP revision (P6-CORE-1), unless they add a parameter. Each goes through section 5 of `docs/phase6.md`.

**P6-CHORUS-S1. Smooth random that keeps moving.** Better for everyone. Priority: medium. Effort: S (Catmull-Rom through the hashed points, four per evaluation instead of two; its overshoot, up to about 1.25, scaled back so the sweep still stays under 95 % of the delay; modelled first). CPU: estimate +0.01x Comp at 6 voices (LFOs are evaluated every 8 samples). No parameter. A/B: a lead vocal and a sustained synth pad in Doubler at Rate 0.8 Hz, Depth 45 %, and the Smooth random shape in Classic. Tests: |pitch| at the points over 0.3 × rms; the repeating share of |pitch| under 15 %; the sweep never past 95 % of the delay; revision 0 bit-identical.

**P6-CHORUS-S4. A Vocal double preset that doubles.** Better for everyone. Priority: medium. Effort: S (factory preset values only: Delay about 20 ms, Depth 30 %; the A/B picks the numbers). CPU: none. No approval for the DSP, but preset values are the user's call. Saved projects and user presets are untouched. A/B: a lead vocal, today's preset against Delay 15, 20 and 25 ms. Test: the preset loads its values.

**P6-CHORUS-S2. Age's drive gentler at low Age.** Taste. Priority: low. Effort: S (drive `1 + 3 × Age²` instead of `1 + 3 × Age`: 1.19 at 25 %, the same 4 at 100 %; filter and hiss unchanged). CPU: none. If the A/B prefers it, it can be the new default through the revision with no parameter; otherwise it stays as is. A/B: a mix bus and a clean electric guitar at −6 dBFS peaks, Age 25 %, today's curve against the new. Tests: THD of the wet at −12 dBFS under 0.2 % at Age 25 %; Age 100 % unchanged.

**P6-CHORUS-S3. An even Flange sweep.** Taste. Priority: low. Effort: S (the Flange sweep made linear in log delay between the same limits). CPU: negligible. As an option it needs a parameter (approval); as a new default, the A/B decides. A/B: a drum loop and white noise in Flange at Rate 0.2 Hz, Depth 100 %, Feedback +60 % (the Slow flange preset). Test: each octave of the first notch's travel gets 10-25 % of the time.

**P6-CHORUS-S5. Spread 100 % by default.** Taste. Priority: low. Effort: S (a parameter default, which needs approval; saved projects keep theirs). CPU: none. A/B: a vocal summed to mono, Ensemble with 3 voices, Spread 60 % against 100 %. Test: the voices' mean LFO is flat at 100 %.

**Changes to round 1's items from the sound view.**
- P6-CHORUS-4 (clock-tied BBD filter): lower. At chorus delays a BBD clocks far above audio (the Juno's about 70 kHz [1]), so the audible band limit is the fixed filters, which Age already has. Keep it only if a long-Delay (20-30 ms) Age setting sounds too bright in the A/B.
- P6-CHORUS-5 (ADAA for Age): lower. At the defaults High cut takes the wet down 12 dB/oct above 9 kHz before the curve, so the third harmonics of what's left land near Nyquist and Age's low-pass follows. S2 (how much distortion) matters more than its aliasing.

## 7. The user's review (8 December 2026)

Approved: S1 (Catmull-Rom smooth random), S4 (the Vocal double preset at about 20 ms, the A/B picking the value), and the taste items S2 (gentler Age), S3 (even Flange sweep) and S5 (Spread 100 % by default), each a new default only if the A/B prefers it. Each gets its design note first; the sound changes go through section 5's A/B and ABX.

## 6. Sources

1. A. Hutchinson (pendragon-andyh), "Juno60: Chorus" analysis (one triangle LFO, right line inverted, rates 0.513 and 0.863 Hz, delays 1.66-5.35 ms, BBD at about 70 kHz, a 12 dB pre-filter, no compander so it distorts when driven, Dimension-D keeps chorus off the bass): https://github.com/pendragon-andyh/Juno60/blob/master/Chorus/README.md
2. J. O. Smith, "Delay-line interpolation": https://ccrma.stanford.edu/~jos/pasp/Delay_Line_Interpolation.html
3. Sound On Sound, "Easy as A-D-T" (2014): https://www.soundonsound.com/techniques/easy-d-t
4. J. O. Smith, "Flanging" (uniformly spaced notches at multiples of 1/delay): https://ccrma.stanford.edu/~jos/pasp/Flanging.html
5. Lit Factory, "Artificial Double Tracking: from Abbey Road to your DAW" (an ADT processor's lag of −15 to +40 ms): https://litfactorynyc.com/journal/artificial-double-tracking-abbey-road-to-your-daw ; Wikipedia, "Automatic double tracking": https://en.wikipedia.org/wiki/Automatic_double_tracking
6. Gearspace, "Chorus plugins?": https://gearspace.com/threads/chorus-plugins.1348829/
7. Gearspace, "Thick and gooey VST chorus plug-ins": https://gearspace.com/threads/thick-and-gooey-vst-chorus-plug-ins.1294336/
8. Gearspace, "Best chorus plugin?": https://gearspace.com/threads/best-chorus-plugin.182129/
9. Gearspace, "Chorus plug-in recommendations": https://gearspace.com/threads/chorus-plug-in-recomendations.1305648/
