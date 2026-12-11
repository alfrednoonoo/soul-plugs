# Phase 6 design note: Soul DS and Soul DS-Mini

**Status: approved (user, 8 December 2026): every recommendation, the layouts and the proposed drops** (`README.md`). No code before it's approved.

The two plugins run one engine (`fancy::dsp::DeEsser`), so one note covers both. Everything approved that still needs a design:

| Item | What | Kind | How it reaches you |
|---|---|---|---|
| DS-S1 | The detector measures the band's energy, and Release sets the end | sound fix | revision 2 (both plugins) |
| DS-S2 | Shelf is a shelf (Shelf and Hiss) | sound fix | revision 2 (both) |
| DSMINI-S1 | Amount's mapping follows S1 | sound fix | revision 2 (DS-Mini) |
| DSMINI-2 | Auto Amount from the engine's band (step 5) | efficiency | revision 2 (DS-Mini), with S1 |
| DS-S3 | Auto release: a short sibilant lets go sooner | parameter, layout | appended, default off; built after S1 is heard |
| DS-S4 | Lookahead 1 ms by default | default | new instances of DS, if the A/B agrees |
| DS-7 | Lookahead 10 and 15 ms | parameter (two choices) | appended choices |
| DS-8 | A sibilance classifier | detection | its cheap form is S1's variant (section 1); the rest proposed dropped (D7) |
| DS-9 | 2x in Wide mode | measurement first | a CI measurement; a note only if it fails (D8) |
| DS-10 | A spectral mode | parameter, layout | proposed dropped (D8) |

The reviews: `research/phase6/sound/ds.md`, `sound/ds-mini.md`, `research/phase6/ds.md` and `ds-mini.md`. Model: `ds-model.py`, beside this note; it reuses round 2's port of the engine and the tests' synthetic voice (round 2's model has the detector gaps, Release's reach, the onsets and the shelf curves quoted below). Mockup: `reference/phase6/93__ds_p6_auto_release_mockup.png`, drawn by `design/phase6-mockup-src/ds_auto_release_mockup.py`.

Both plugins are at DSP revision 1 (v1.7.5: DS-11, CORE-6). S1, S2 and DSMINI-S1 make **revision 2** of the engine, so DS-Mini stays equivalent to DS at every revision (DSMINI-1's test runs at revision 2 too). Revisions 0 and 1 keep their code, and their legacy render tests prove it.

## 1. DS-S1: the band's energy, and Release sets the end (revision 2)

**Today** (`DeEsser.cpp:562-583`) the band's level is its peak, held 1 ms and then falling at 20 dB/s, against the full band's 50 ms RMS. The voice's buzz puts a peak in the band every period, so the vowels read within 2.3 dB of the "s", and the slow fall means the cut outlasts the "s" by over 400 ms whatever Release says.

**The design.** The band's level becomes its mean square through a 5 ms one-pole, in dB, against the 50 ms full-band reference as now. The hold and the 20 dB/s fall go: the level ends with the "s", and the follower's Release sets how the cut lets go. It applies to the High and Low bands, in Relative and absolute threshold; Hiss keeps its own detector.

**The offset.** The new level reads far lower than the held peak (the "s" by about 11 dB, the vowels by 18), so revision 2 adds a fixed offset to it. Then a Threshold means about what it meant: the default and the factory presets still sit between the vowels and the "s". On the test voice the gap's middle is −11.7 dB, so an offset of **−16 dB** puts it at the default Threshold, −28 (model part 1). That figure is provisional; the A/B sets it on your clips, as round 2 said. The meter's sibilance level shows the level with the offset, so Threshold and meter still read together, and Learn works on it unchanged.

Model (part 1), at the defaults (Threshold −28, Range −12):

| | The "s", 4-9 kHz | Vowels, 4-9 kHz | Vowels, full band |
|---|---|---|---|
| Today | −8.42 dB | −2.60 dB (a static bell) | −0.21 dB (CI's figure) |
| S1, offset −16 | −4.29 dB | −0.16 dB | −0.01 dB |

The "s" is cut less at the default than today because today's figure includes the static cut on everything; Threshold or Range take it further. The presets, with S1 and the offset, against the test voice: Default (−28) is 4.5 dB clear of the vowels and 5.2 dB into the "s"; Strong vocal (−32) is 0.5 dB into the vowels and 9.2 into the "s", so it touches the loudest vowels, as a strong setting may.

From round 2's model, at the Threshold that cuts the "s" 6 dB: the vowels' 4-9 kHz lose 0.23 dB with S1 against 0.97 today; the cut is under 1 dB 25 ms after the "s" at Release 5 ms and 154 ms at 60 ms (today over 400 ms at any Release).

**The variant to A/B: a 5 ms full-band reference** (DS-8's cheapest form, a band-to-full ratio over a few ms). The full band's RMS also over 5 ms: the gap grows from 9.6 to 15.0 dB, the vowels lose 0.17 dB at the same cut, and the cut ends 14 ms after the "s" at Release 5 ms. Its risk is that a loud vowel onset raises the reference at once and so shields an "s" next to it. The A/B picks between the two (D2), with the offset set for each. 24 dB/oct already exists as Filter slope and works with S1 (gap 16.3 dB); its default stays 12.

**CPU.** None: one `log10` per detector per sample as now; the hold and fall go.

**A/B.** Three vocal clips (a bright female voice, a male voice, a fast rap or spoken part), at the defaults and after Learn, revision 1 against S1 and the variant. Listen to the syllable after each "s" and to the vowels' air.

**Tests.** On the tests' voice: a 6 dB cut on the bursts' 4-9 kHz with the vowels' 4-9 kHz under 0.4 dB; the cut under 1 dB within 40 ms of a burst's end at Release 5 ms; the vowels test measures 4-9 kHz as well as full band; revisions 0 and 1 unchanged.

## 2. DS-S2: Shelf is a shelf (revision 2)

**Today** the Shelf and Hiss cut is `x + (g − 1)·HP₂(x)` (`:841`, `:850`). The high-pass's phase defeats the subtraction, so at a 12 dB cut it lifts 5 kHz by 1.5 dB and cuts 8 kHz by only 0.4.

**The design.** The minimum-phase Shelf and Hiss become an SVF high shelf, `LP + √g·k·BP + g·HP`, with the corner moved by g^¼ so half the cut in dB lands at Freq. The same SVF as now, its coefficients rebuilt only while the gain moves, as the bell's are. Linear phase and Wide are unchanged.

From round 2's model, Freq 6.2 kHz:

| | 3 kHz | 4 kHz | 5 kHz | 6 kHz | 8 kHz | 10 kHz | 16 kHz |
|---|---|---|---|---|---|---|---|
| −12 dB today | +1.0 | +1.4 | +1.5 | +1.2 | −0.4 | −2.4 | −8.0 |
| −12 dB, S2 | −0.7 | −1.9 | −3.7 | −5.6 | −8.9 | −10.7 | −11.9 |

The Harsh cymbals preset (8 kHz, −6 dB) stops lifting 6 kHz (+1.0 dB today, −1.3 with S2). In DS-Mini the Sibilance and Hiss profiles get the same: at Amount 5, 4 kHz goes from +1.3 to −2.7 dB and 8 kHz from −2.1 to −7.9 dB.

**A/B.** Harsh cymbals on an overhead or drum bus; a bright vocal in Shelf at Range −12; Hiss on a dialogue clip with room noise; DS-Mini's Podcast preset on speech.

**Tests.** Freq 6.2 kHz, a steady −12 dB: nothing above +0.1 dB, −6 ± 0.5 dB at Freq, within 0.5 dB of −12 at 16 kHz.

## 3. DSMINI-S1 and DSMINI-2 (revision 2)

**Mapping.** DS-Mini sets Threshold at −4 dB per Amount step (`DsMiniProcessor.cpp:102`). With S1 only about 10 dB separates vowels from "s", so 4 dB a step would cross it in under three steps. At revision 2: Threshold = −8 − 1 × Amount dB on S1's level without the offset, which is (−8 + offset) − Amount in the engine's Threshold, −24 − Amount with −16. Range stays −1.8 × Amount; Amount 0 still does nothing. Hiss keeps its mapping (its detector doesn't change). Auto Amount's ±3 then moves Threshold ±3 dB and Range ±5.4 dB. The presets' Amounts (3, 4, 5, 7) keep their names and order. "Save as Soul DS preset" writes the mapped Threshold, as now. If the A/B picks S1's 5 ms-reference variant, the −8 and the 1 dB a step are re-tuned the same way on its gap.

From round 2's DS-Mini model (Female voice profile): the "s" is cut 2.8, 5.9 and 7.9 dB at Amount 2, 5 and 8, and the vowels' 4-9 kHz lose 0.08, 0.21 and 0.48 dB (today at Amount 5: −7.4 and −2.27).

**DSMINI-2.** Auto Amount reads the engine's S1 band power per chunk instead of running its own filter. That's the same kind of value it averages now, so its ±3 window behaves as before. It changes output only with Auto on, so it goes into revision 2 with S1.

**A/B.** The vocal clips of S1 through the Female and Male profiles at Amount 3, 5 and 7.

**Tests.** Female voice at Amount 5: the bursts' 4-9 kHz cut by at least 5 dB, the vowels' under 0.4 dB; the "s" cut grows with every step from 1 to 10; test 3 measures the vowels at 4-9 kHz too; the equivalence test at revision 2.

## 4. DS-S3: Auto release

The review asked for this to be modelled once S1 has been heard. The design is here so the batch is complete; it's **built after S1's A/B** (it needs S1's detector to mean anything), with this model re-run on S1's final settings.

**Parameter.** `autoRelease` ("Auto release"), a toggle, default off, appended. Off is exactly the Release knob.

**DSP.** The follower counts how long the current event has lasted: the time the target has been over 0 since the cut was last under 0.5 dB. When it releases, it uses

`Release × clamp (length / 80 ms, 0.25, 1)`,

so a "t" of 20 ms or less releases at a quarter of Release and an "s" of 80 ms or more at all of it. That's what Weiss's DS1-MK3 does with its program-dependent release, measured here by the event's length, the direct measure of short, rather than the band's crest. One counter and one division when the release starts.

Model (part 2), S1, Release 60 ms, a voice whose bursts alternate a 15 ms "t" and a 100 ms "s": after the "t" the cut is under 1 dB 124 ms later, 72 with Auto release; after the "s", 153 ms either way.

**Layout (mockup 93).** A checkbox "Auto release" in the EDIT drawer at (420, 62, 160, 20), right of the Lookahead row, with a note under it at (420, 88, 230, 44): "Lets go sooner after a short sibilant, such as a "t": a quarter of Release at 20 ms or less, all of it from 80 ms." DS-Mini doesn't get it: its profiles set Release.

**A/B.** A fast rap vocal, Release 60 ms, off against on.

**Tests.** Off bit-identical; a 15 ms burst releases at a quarter of Release, a 100 ms burst at all of it.

## 5. DS-S4: Lookahead 1 ms by default

With S1 the first 10 ms of an abrupt burst is cut 2.7 dB with Lookahead off, 3.4 dB at 1 ms and 3.9 dB at 2 ms (round 2's model; real sibilants rise more slowly than the tests' bursts). If the A/B prefers 1 ms, Lookahead's default becomes 1 ms for **new instances of DS**, 48 samples of latency at 48 kHz.

Old projects keep theirs: every state since v1.3.0 stores Lookahead, and a missing one would still read its old default (`valueForMissingParameter`, as COMP-S3 does). The factory presets are written as differences from the defaults, so they all get 1 ms too; any that should stay off say so. DS-Mini keeps its own Lookahead (Off or 2 ms) and default: its Podcast preset already uses 2 ms.

**A/B.** The vocal clips of S1, with S1, Lookahead Off against 1 ms.

**Tests.** A new instance reads 1 ms; the host harness's default-value and latency tests updated.

## 6. DS-7: Lookahead 10 and 15 ms

Lookahead's choices gain "10 ms" and "15 ms", appended after "5 ms" so saved indices keep their meaning, as Detection's Hiss was. Pro-DS goes to 15 ms. The delay line grows to 15 ms; latency 480 and 720 samples at 48 kHz. It's not automatable, as now. No layout change: the drawer's dropdown lists them. DS-Mini keeps Off and 2 ms.

**Tests.** Latency at each choice; the "first 1 ms" test at 10 and 15 ms.

## 7. DS-8, DS-9 and DS-10

- **DS-8** (Pro-DS's Single vocal classifier). Its cheapest form, a band-to-full ratio over a few ms, is S1's variant above. The full classifier (spectral centroid or a high-to-low ratio per frame) is proposed dropped: S1 gives 9.6 to 16 dB of separation where today has 2.3, and a classifier would only be worth modelling if the A/B still hears vowels being cut (D7).
- **DS-9** (2x in Wide). Round 1 set the condition: measure first. A CI measurement goes in with this batch: a 15 kHz tone with a 6 kHz burst at a 12 dB cut in Wide. Only if aliasing is above −90 dBFS does 2x get its own note (D8).
- **DS-10** (a spectral mode). Large, a frame of latency and a new layout, for a gain S1 and S2 mostly deliver. Proposed dropped from Phase 6 (D8).

## 8. Decisions for you

- **D1. S1, S2, DSMINI-S1 and DSMINI-2 together in revision 2** (recommended).
- **D2. S1's reference: 50 ms (as now) or 5 ms,** by the A/B.
- **D3. S1's offset set on your clips,** −16 dB on the test voice; DS-Mini's mapping follows it.
- **D4. Auto release as a drawer checkbox, by the event's length,** built after S1's A/B (mockup 93).
- **D5. Lookahead 1 ms for new DS instances,** if its A/B agrees; DS-Mini unchanged.
- **D6. Lookahead 10 and 15 ms as appended choices** (DS only).
- **D7. The full classifier (DS-8) dropped.**
- **D8. DS-9 measured first; DS-10 dropped.**

## 9. Order of work and release

One push: revision 2 (S1 and its variant behind a build switch until the A/B, S2, DSMINI-S1, DSMINI-2), DS-7, the DS-9 measurement, tests, manual and checklist. Then the A/Bs on your clips, which set the offset, the reference and S4. Auto release follows in a second push, after S1's A/B.

## As built (11 December 2026, branch `p6-ds-rev`)

One push, as section 9 says. Code: `fancy-core/include/fancy/dsp/DeEsser.h`, `fancy-core/src/DeEsser.cpp`, `plugins/ds/src/DsProcessor.cpp` (DS-7), `plugins/dsmini/src/DsMiniProcessor.*`. Tests: `tests/DsRound2Tests.cpp`, with `tests/LegacyDeEsserV175.*` (the engine before round 2, for revisions 0 to 2). A/B files: `docs/research/phase6/ab/ds-round2.json` and `dsmini-round2.json` (`"old": 2`).

- **Revision 3, not 2.** Step 4 had already used revision 2 for Linear phase on `LinearCrossover2`, so S1, S2, DSMINI-S1 and DSMINI-2 are revision 3 of the engine, for both plugins.
- **S1** replaces the held peak with the band's mean square through a 5 ms one-pole, plus `DeEsser::bandOffsetDb` (-16), for the High and Low bands. The variant is `DeEsser::shortFullReference` (off): on, the full-band reference is over 5 ms too and the offset is -18 (the model's gap mid-point on the test voice for that reference: -9.8 dB, against -11.7 with 50 ms). Hiss keeps its 15 ms envelope; the peak's `log10` isn't computed at revision 3.
- **S2** is `LP + sqrt(g) k BP + g HP` written as `x + (sqrt(g) - 1) k BP + (g - 1) HP`, so a gain of exactly 1 is the input to the bit, as the bell's. Its coefficients (`shelfFor`) are cached as the bell's.
- **DSMINI-S1**: `mapProfile` takes the revision; at 3, Threshold is `(-8 + bandOffsetDb) - Amount`. "Save as Soul DS preset" writes the instance's mapping.
- **DSMINI-2**: the engine sums the detector's band and full-band energy per sample (revision 3 only), and DS-Mini reads them after each block, averaging over 2 s one block at a time; so Auto Amount follows one block later than before. The fading-out engine's sums are dropped.
- **DS-7**: the delay lines are sized for 15 ms at every revision; the choices are appended, so saved indices keep their meaning.
- **Tests pinned to revision 2**, since a new instance now runs 3: DS-Mini's "the default cuts the bursts by 6 dB" (revision 3 cuts them 5.4 dB full band, 5.9 dB at 4-9 kHz: the new test checks the latter), the revision 0 equivalence and Auto Amount's smoothing tests in `DsMiniP6Tests.cpp`, the v1.7.0 profiles test in `DsMiniW2bTests.cpp`, and P6-DS-11's settled gain in `DsP6Tests.cpp`.
- **Test figures** (round 2's port with S1 and the offset, measured as the tests do): the 6 dB cut on the bursts' 4-9 kHz at Threshold -31.0, the vowels' 4-9 kHz -0.24 dB; Release 5 ms at the defaults, the cut under 1 dB 17.8 ms after a burst at worst; S2 at Freq 6.2 kHz, -12 dB: 1 kHz -0.01, 5 kHz -3.66, 6.2 kHz -6.00, 16 kHz -11.94; DS-Mini Female voice, the bursts' 4-9 kHz -1.4 to -9.2 dB at Amount 1 to 10, the vowels' -0.21 dB at 5.
- **DS-9** is the `ds round 2 DS-9 wide aliasing measurement`: the gain's power above 9 kHz, folded with a -6 dBFS 15 kHz tone, against -90 dBFS.
