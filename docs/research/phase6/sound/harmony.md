# Soul Harmony: Phase 6 sound review

Round 2 of Phase 6 (`../BRIEF.md`, "Round 2"): sound first, then performance and efficiency. Round 1 (`../harmony.md`) is reused for CPU, the hot spots and the list of leaders; its items are referred to by number. The design survey (`docs/research/harmony-survey.md`) isn't repeated. Notes only: nothing here is approved or built.

The findings that matter most:

1. **Humanize's timing drift detunes the voices more than its pitch drift does.** Humanize moves each voice's Lag by up to ±10 ms along a smooth random curve at 0.7 Hz. A delay that moves bends the pitch by its slope, so the timing drift also detunes: at the default 30 % its detune has rms 3.2 cents and peaks at 11.3, against the pitch drift's 1.8 and 3.6. At 100 % the two together peak at 41 cents and are over 10 cents 41 % of the time. That is an out-of-tune harmony: listeners pick ±12 cents as out of tune, and in harmony small changes "cause large changes in beats and roughness" [1]. The design note promises ±12 cents at 100 %. Holding the timing offset still through each sung note and moving it only between notes keeps the timing variation and drops the hidden detune (S1). It also stops the linear Lag read's fraction from sweeping, which today puts an AM on the top partials at a median 47 Hz (sidebands −29 dB at 8 kHz).
2. **The voices all have the lead's own vowel colour.** With Keep formants on, every voice copies the lead's grains at their own length, so three voices sound like one singer three times. Sound On Sound's Waves Harmony review sets "a small formant offset in opposite directions to give the harmony voices a slightly different character", "one or two in either direction is usually enough" [2]. The engine already resamples grains for Formant, per grain; a per-voice factor costs nothing. Round 1 deferred this as P6-HARMONY-8 (parameters); the sound view raises it, and S2 offers a default without new parameters.
3. **Round 1's grain-read item (P6-HARMONY-1, Hermite) keeps its place, with a smaller audible gain at the defaults**: High cut at 12 kHz on the voices hides the worst of the linear read's top-octave loss, but not its grain-to-grain swing at 5-10 kHz.

The model is `harmony-sound-model.py`, beside this file.

## 1. What shapes the sound

In signal order. `plugins/harmony/src/HarmonyDsp.cpp` unless named.

| Block | What it does to the sound | Code |
|---|---|---|
| Detector and voicing | which notes are sung and when the voices sound at all (McLeod NSDF, clarity threshold by Sensitivity, octave guard) | `:534-765` |
| Note choice and centre | the voice's target; `p − c` (the singer's vibrato and drift) copied into every voice | `:767-902` |
| Glide, vibrato, Humanize pitch | target slides (40 ms), own vibrato (off by default), smooth random pitch drift ±12 cents × Humanize at 0.7 Hz | `:858-880`, `:927-941` |
| Pitch marks | one per period, signed peak, sub-sample | `:1036-1180` |
| Shifter | TD-PSOLA: two-period Hann grains, linear reads, time factor `2^(Formant/12)` (× ratio with Keep formants off), power `√(g / ratio)` | `:1184-1337`, `:1272` |
| Unvoiced path | delayed input × Breaths (60 %: −24 dB) at the voice's level, 10 ms crossfades | `:1491-1535` |
| Lag and Humanize timing | Lag × 0.8 / 1.0 / 1.2 plus ±10 ms × Humanize drift, a 30 ms smoother, **linear** fractional read | `:1434-1443`, `:1553-1564` |
| Pan, tone, mix | constant-power pan, Low cut 120 Hz, High cut 12 kHz, Wet, Dry (or Snap on the lead) | `:1565-1619` |

## 2. Best-sounding methods

Numbers from the model (48 kHz, 10 minutes, three voices pooled).

| Humanize | Detune from the timing drift (rms / peak) | From the pitch drift | Together: peak, time over 10 cents |
|---|---|---|---|
| 30 % (default) | 3.2 / 11.3 cents | 1.8 / 3.6 | 12.4 cents, 0.8 % |
| 100 % | 10.8 / 38.1 | 6.0 / 12.0 | 41.1 cents, 41 % |

The Lag read is linear; while the delay moves, its fraction runs round at slope × rate, a median 47 Hz and up to 313 Hz at Humanize 30 %, and the read's loss swings with it: at half a sample −0.47 dB at 5 kHz, −1.25 at 8 kHz, −2.0 at 10 kHz, which as an AM puts sidebands at −37, −29 and −25 dB around those partials. Held still, the same loss is a steady small tilt.

CPU against Soul Harmony's own (round 1: 1.59x Comp at the defaults) or Soul Comp at its defaults.

| Block | Ours | Method judged best for sound | Why (who says so) | CPU against ours | Verdict | Source |
|---|---|---|---|---|---|---|
| Shifter | TD-PSOLA, formants kept | same for one voice; leaders add a vocal-tract or per-voice formant model | Waves Harmony: "the formant correction ... helps to keep them sounding as natural as possible" [2] | | best (round 1) | [2] |
| Grain read | linear | Hermite | round 1; at the defaults High cut (12 kHz) hides the worst, not the 5-10 kHz swing | +0.05x Comp (round 1) | **should change** (round 1's P6-HARMONY-1) | round 1 |
| Humanize timing | Lag drifts continuously during notes, so it bends the pitch | timing offsets that change only between notes; or a slope capped so the bend stays under 2 cents | a real backing singer comes in early or late, not sharp or flat because of it; the bend reaches 38 cents at 100 % [1] | none (a hold per run instead of a moving target) | **should change** (S1) | [1], model |
| Humanize pitch | ±12 cents × Humanize, smooth random | same; SOS: "a hint of pitch detuning" [2] | | | fine | [2] |
| Voice character | all voices the lead's formants (one global Formant) | small per-voice formant offsets, opposite in direction, ±1-2 semitones [2]; Antares models a vocal tract per voice (round 1) | [2] | none: the time factor is already per grain (`:1272`) | **should change** (S2, and round 1's P6-HARMONY-8) | [2] |
| Lag | 15 ms × 0.8-1.2 | SOS sets "maybe 40 or 50 ms of delay" on the side voices [2] | ours reaches 50 ms; 15 ms is a tighter default | | fine (a preset could show the wider setting) | [2] |
| Vibrato | the singer's own, identical in every voice, plus an optional sine | voices with partly their own vibrato | inferred: three voices whose vibrato moves in step with the lead's is a harmonizer's tell; no source found | none | taste (S3) | |
| Unvoiced | delayed input × Breaths | same | survey | | best | survey |
| Tone | Low cut 120 Hz, High cut 12 kHz | same | | | best | |

## 3. The leaders' sound

Round 1's leaders (`../harmony.md` §4), plus one praised for its sound. "Ours" judges sound.

| Plugin | What people hear | How it's made | Ours |
|---|---|---|---|
| **Waves Harmony** (also praised for sound) | "good sound quality with believable harmonies, as long as you don't use excessive formant shifting"; "can sound very natural" [2] | per-voice formant (coarse and fine), delay, detune, filter; a Spreader for per-voice variation; formant compensation [2] | **worse** on voice character (one global Formant: S2, P6-HARMONY-8); equal on pitch quality; Humanize **worse** until S1 |
| Antares Harmony Engine Evo | voices with their own throat character, Choir | per-voice vocal-tract model (round 1) | **worse** on character; S2 is the cheap part of it |
| iZotope Nectar 4 Voices | styles with variation in time and pitch | round 1 | equal on variation once S1 makes timing and pitch separate |
| Eventide H910 / Quadravox | the splice character | round 1 | different aim |
| FL Studio Pitcher | per-voice Gender (formant) | round 1 | **worse** on per-voice formant (S2) |
| Graillon 3, Pitchproof, MAutoPitch | free shifters | round 1 | equal or better |

## 4. Sound mistakes

Only those round 1 didn't list.

| Mistake | Why it matters | Ours | Source |
|---|---|---|---|
| Timing humanization by a delay that keeps moving through the note | the delay's slope detunes the voice: up to 11 cents at 30 %, 38 at 100 %, more than the pitch drift the knob promises | **MISTAKE** `HarmonyDsp.cpp:1441`, with the drift `:927-941` | [1], model |
| A moving fractional delay read linearly | the read's high-frequency loss swings at the fraction's rate (median 47 Hz), an AM on the top partials | **MISTAKE (minor)** `HarmonyDsp.cpp:1556-1563`; gone once S1 holds the delay still in a note | model |
| Every voice with the lead's formants | the harmony sounds like one singer copied | taste with a strong source: [2] | [2] |

## 5. Proposed items

All are new-instance changes through Harmony's next DSP revision (P6-CORE-1), unless they add a parameter. Each goes through section 5 of `docs/phase6.md`.

**P6-HARMONY-S1. Humanize's timing without the detune.** Better for everyone. Priority: high. Effort: S (each voice's timing offset is drawn at the start of each voiced run and held through it; between runs, while the voice plays the unvoiced path or is silent, it moves to the next value over the 30 ms smoother; the pitch drift stays as it is; modelled first). CPU: none (the same smoother, its target set once per run). No parameter; the knob then does what the note says: ±10 ms of timing and ±12 cents of pitch at 100 %. A/B: a lead vocal with three voices in Scale mode, Humanize 30 % and 100 %, today's against the new. Tests: during a held voiced note the voice's pitch stays within the pitch drift's ±12 × Humanize cents of its target (today up to 41 at 100 %); the onset times still spread by ±10 ms × Humanize across runs; Humanize 0 bit-identical; revision 0 bit-identical.

**P6-HARMONY-S2. Voices with their own character.** Taste. Priority: medium. Effort: S (a per-voice formant offset added to the global Formant in each shifter's time factor, `:1272`). CPU: none. Two ways: (a) round 1's P6-HARMONY-8, three parameters in the drawer (needs approval for parameters and layout); (b) as a new default with no parameter, Soprano +1, Alto 0, Tenor −1 semitone, "opposite directions" as SOS sets them [2], applied only with Keep formants on. The A/B decides whether (b) becomes the default; (a) is the control if the user wants it. A/B: a lead vocal, three voices in Scale mode, voices panned as default, offsets 0 against ±1 and ±2 semitones. Tests: each voice's formant moved by its offset within round 1's 8 % target; offsets 0 bit-identical.

**P6-HARMONY-S3. Voices that follow the singer's vibrato less.** Taste. Priority: low. Effort: S (a per-voice factor on `p − c` before it's added, with the voice's own Vibrato able to fill in). CPU: none. Needs a parameter ("Follow vibrato", 0-100 %, default 100 % keeps today's sound; approval). A/B: a vocal with wide vibrato, Follow 100 % against 50 % with Vibrato 20 %. Tests: at 100 % bit-identical; at 0 % a voice's pitch against its target shows none of the lead's vibrato.

**Changes to round 1's items from the sound view.**
- P6-HARMONY-1 (Hermite grain reads): stays high. At the defaults High cut (12 kHz) hides the worst of the loss, but the grain-to-grain swing at 5-10 kHz (−0.47 to −2.0 dB at half a sample) is below it.
- P6-HARMONY-8 (per-voice formant): raised from low to medium, as S2's control.
- P6-HARMONY-9 (spectral-envelope engine for large shifts): unchanged. SOS notes that "more than a slight amount" of formant shift "can make some voices sound noticeably processed" [2], so small per-voice offsets (S2) come before a heavier engine.

## 7. The user's review (8 December 2026)

Approved: S1 (timing held through each note), S2 both ways ((b) default offsets +1/0/−1 semitone if the A/B prefers them, and (a) per-voice Formant parameters, P6-HARMONY-8, with (b)'s values as their new-instance defaults if adopted; a mockup first), and S3 ("Follow vibrato", default 100 %). Each gets its design note first; the sound changes go through section 5's A/B and ABX.

## 6. Sources

1. Wikipedia, "Cent (music)", on perception (student musicians' recognition of ±12 cents as out of tune; "in harmony very small changes can cause large changes in beats and roughness of chords"): https://en.wikipedia.org/wiki/Cent_(music)
2. Sound On Sound, Waves Harmony review (per-voice formant offsets "in opposite directions", "one or two in either direction is usually enough", 40-50 ms delay on side voices, "a hint of pitch detuning"; "believable harmonies, as long as you don't use excessive formant shifting"): https://www.soundonsound.com/reviews/waves-harmony
