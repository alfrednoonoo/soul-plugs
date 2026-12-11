# Phase 6 design note: Soul Harmony

**Status: approved (user, 8 December 2026): every recommendation, the layouts and the proposed drops** (`README.md`). No code before it's approved.

This note covers everything approved for Harmony that still needs a design:

| Item | What | Kind | How it reaches you |
|---|---|---|---|
| HARMONY-S1 | Humanize's timing held through each note | sound fix | revision 1 |
| HARMONY-8 (S2 a) | Per-voice Formant (round 1, step 6; raised to medium) | parameters, layout | appended, default 0 st |
| HARMONY-S2 b | Voices +1, 0 and −1 semitone of formant by default | taste | the new parameters' defaults, if the A/B prefers them |
| HARMONY-S3 | Follow vibrato | parameter, layout | appended, default 100 % |
| HARMONY-9 | A spectral-envelope engine (round 1, step 6) | parameter | proposed left out of Phase 6 (D6) |

The reviews: `research/phase6/sound/harmony.md` and `research/phase6/harmony.md`. Model: `harmony-model.py`, beside this note. Mockup: `reference/phase6/87__harmony_p6_formants_mockup.png`, drawn by `design/phase6-mockup-src/harmony_formant_mockup.py`.

Harmony is at DSP revision 0: v1.7.5's HARMONY-4 changed only the bypassed output and needed none. S1 makes **revision 1**, which step 5's HARMONY-1 (cubic grain reads) joins if they're built in the same push. Revision 0 keeps its code, and its legacy render tests prove it.

## 1. HARMONY-S1: Humanize's timing held through each note (revision 1)

Each voice's lag target is Lag plus Humanize × 10 ms × a smooth random curve: a new value every 1/0.7 s, cosine-interpolated, fixed seed per voice (`HarmonyDsp.cpp:927-941`, `:1440`). It passes a 30 ms smoother into a fractional delay after the shifter. A delay that moves is a pitch change, so during a held note each voice slides in pitch as its timing drifts. That's the detune the review found, separate from Humanize's own pitch drift.

In revision 1 the timing value is read once at the start of each voiced run and held through the run. Between runs, while the voice is silent or on its unvoiced path, the target follows the curve as today, so the next run starts from a new value with no jump. Humanize's pitch drift (±12 cents × Humanize) is unchanged.

Model (part 1), Humanize 100 %, 3 s notes with 0.25 s gaps, 40 s:

| | Worst pitch error from timing during held notes | Onset spread across runs (sd) |
|---|---|---|
| Today | 36.2 cents | 4.8 ms |
| Revision 1 | 4.3 cents (the smoother settling early in a run) | 4.8 ms |

So the knob then does what its note says: ±10 ms of timing and ±12 cents of pitch at 100 %.

**Cost.** None: the same smoother, its target set once per run.

**A/B.** A lead vocal, three voices in Scale mode, Humanize 30 % and 100 %, revision 0 against 1.

**Tests.** During a held voiced note each voice's pitch stays within ±12 × Humanize cents of its target, plus 5 cents (today up to 41 at 100 %); onset times still spread by ±10 ms × Humanize across runs; Humanize 0 bit-identical; revision 0 unchanged.

## 2. HARMONY-8 and S2: per-voice Formant

**Parameters.** `sopFormant`, `altoFormant` and `tenFormant` ("Soprano formant", "Alto formant", "Tenor formant"), −6 to +6 semitones in steps of 0.1, appended. Each is added to the global Formant in that voice's shifter time factor (`:1272`), `exp2 ((Formant + voice) / 12)`, and smoothed over 50 ms as Formant is. They apply with Keep formants on or off, as Formant does. The range stops at ±6 because round 1's PSOLA formant test holds its 8 % target only for small moves. Bigger ones need HARMONY-9's engine (section 4).

**Defaults: S2 (b).** The A/B decides between 0, 0 and 0 (today's sound) and +1, 0 and −1 semitone (soprano brighter, tenor darker, in opposite directions as Sound On Sound sets them).
- If 0 wins, the defaults are 0 and every saved project renders as today.
- If +1, 0 and −1 wins, those are the parameters' defaults for new instances. A state saved before them has no such parameters and would load the new defaults, changing its sound. So `stateVersion` is bumped, and the migration writes 0 into all three for older states (D2).

**Layout (mockup 87).** A "VOICE FORMANTS" group in the EDIT drawer, in the empty space under the note. Its title is at drawer (24, 308), and the Soprano, Alto and Tenor knobs are at (24 + 80 i, 326, 76, 99), Lag's size and colour, bipolar about 0. The window doesn't grow. Tooltip: "Moves this voice's formants up or down on top of Formant: brighter or darker, as a different singer would sound."

**A/B.** A lead vocal, three voices in Scale mode with today's pans, offsets 0 against ±1 and ±2 semitones.

**Tests.** Each voice's formant moves by its offset within round 1's 8 % target; offsets 0 bit-identical; an old state loads with 0 in all three (if the defaults change).

## 3. HARMONY-S3: Follow vibrato

**Parameter.** `followVibrato` ("Follow vibrato"), 0 to 100 %, default 100 %, appended. 100 % is today's sound, bit for bit.

**DSP.** The voices shift the singer's own voice, so they carry the singer's vibrato and scoops in full. With Follow below 100 %, each voice's offset gets `− (1 − Follow) × (sung − ref)` while the hop is voiced, where `ref` is the sung pitch through a 2 Hz two-pole low-pass. That moves the voice towards the note's steady pitch, and the voice's own Vibrato control can then add a vibrato of its own. The low-pass snaps to the sung pitch when a voiced run starts and when the sung note changes: in Scale mode when the chooser's note changes, and in MIDI and Fixed when the nearest semitone of the sung pitch changes, with ±0.6 semitone hysteresis.

Model (part 2), Follow 0 %, a lead with a 5.5 Hz ±50 cent vibrato, then a two-semitone step, then a one-semitone glide over 150 ms:

| Reference | Vibrato left in the voice | Worst error after the step | Through the glide |
|---|---|---|---|
| Harmony's 200 ms mean centre | ±4.5 cents | 198 cents | 67 cents |
| 2 Hz low-pass | ±5.9 cents | 196 cents | 72 cents |
| **2 Hz low-pass, snapped on a new note** | ±5.9 cents | 12 cents | 44 cents |

Without the snap a voice would slide 200 ms behind every note change. With it, only a slow glide is smoothed (44 cents behind at worst at Follow 0, half that at 50 %).

**Cost.** Two one-poles per voice per hop: nothing measurable.

**Layout (mockup 87).** A "Follow vibrato" knob in the drawer at (390, 326, 100, 99), under Lag. The drawer note's last clause, "the voices keep your own vibrato in any case", becomes "the voices keep your own vibrato unless Follow vibrato is turned down". Tooltip: "How much of your own vibrato and scoops the voices copy. Lower it for straighter voices, and add their own with Vibrato."

**A/B.** A vocal with wide vibrato, Follow 100 % against 50 % with Vibrato 20 %.

**Tests.** 100 % bit-identical; at 0 % a voice's pitch against its target shows under 10 cents of the lead's vibrato; after a note change the voice is within 20 cents of its new target in 30 ms.

## 4. HARMONY-9

A spectral-envelope engine (true envelope or LPC, divided out before PSOLA and put back after) would keep vowels at ±12 semitones as well as at ±4. It's L effort, a second engine with its own CPU and latency, and round 2 found that small per-voice offsets (section 2) come first. Proposed: left out of Phase 6, kept on the list for later (D6).

## 5. Decisions for you

- **D1. S1: timing held per voiced run** (recommended).
- **D2. If S2 (b)'s +1, 0 and −1 wins,** it becomes the defaults with a migration writing 0 into old states.
- **D3. Per-voice Formant at ±6 semitones,** three knobs in the drawer (mockup 87).
- **D4. Follow vibrato's reference: a 2 Hz low-pass snapped on each new note** (recommended).
- **D5. Follow vibrato as one global knob** in the drawer, not one per voice.
- **D6. HARMONY-9 left out of Phase 6.**

## 6. Order of work and release

One push: revision 1 (S1, and HARMONY-1 if step 5 is built with it), the four parameters, the drawer controls, the migration if D2 applies, tests, manual and checklist. Then the A/Bs on your clips.

## As built (11 December 2026, branch `p6-harmony-rev`)

One push, as section 6 says, without HARMONY-1 (step 5 isn't built). Code: `plugins/harmony/src/Harmony*`. Tests: `tests/HarmonyTests.cpp` ("Harmony round 2"). A/B file: `docs/research/phase6/ab/harmony-round2.json` (`"old": 0`; per-voice formants and Follow vibrato are settings, judged in REAPER).

- **S1:** the hold uses the output's voicing (the sample before each hop) and the voice's activity there, so it lines up with what the lag delays. Humanize 0 renders as revision 0 to the bit.
- **S2 (b):** not decided yet. The three parameters default to 0, so nothing saved moves. If the A/B prefers +1, 0 and −1, the defaults change with a `stateVersion` bump writing 0 into older states (D2).
- **S3:** the snap differs from the note in two ways, both for the "within 20 cents in 30 ms" test: the semitone rule (0.6 st hysteresis) applies in Scale mode as well as the chooser's note, since the chooser follows the 200 ms centre and would snap up to 100 ms late; and after a new note the reference keeps snapping for 4 hops (8 ms at 48 kHz), so a detector frame caught between the two notes doesn't leave the reference half a semitone off.
- **Layout:** as mockup 87; the drawer note's last clause now reads "the voices keep your own vibrato unless Follow vibrato is turned down". The manual's `harmony-edit.png` needs the new screenshot at the release.
- **CPU:** no new cost measured: the existing `Harmony CPU measurement` covers revision 0's path; the additions are per-hop arithmetic.
