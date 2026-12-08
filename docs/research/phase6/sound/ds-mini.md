# Soul DS-Mini: Phase 6 sound review

Round 2 of Phase 6 (`../BRIEF.md`, "Round 2"): sound first, then performance and efficiency. Round 1 (`../ds-mini.md`) is reused for CPU (defaults 0.576 %, 1.29x Comp, run 42915095422), the hot spots and the leaders. DS-Mini is Soul DS's engine behind one knob, so **every finding of `ds.md` (this folder) applies here** and isn't repeated. This file covers what the knob does to them. Revision 1 (P6-DS-11, Amount smoothed) is DS's and is built. Notes only: nothing here is approved or built.

The three findings that matter most:

1. **On the tests' voice every Amount is a static EQ** (§2). Amount sets Threshold at −4 dB a step (`DsMiniProcessor.cpp:102`), and DS's peak detector reads the vowels near 0 dB relative (+1.8 dB at the 90th percentile in `ds.md`). So from Amount 1 or 2 the vowels are over Threshold all the time: at Amount 2, 5 and 8 the Female voice profile cuts them more than 1 dB for 100 % of their time. Their 4-9 kHz loses 0.97, 2.27 and 3.61 dB, while the "s" loses only 3.0, 7.4 and 11.3 dB. In practice Amount is a depth knob for a fixed bell. Test 3 (`docs/ds-mini.md`) passes because it measures the vowels full band.
2. **DS's S1 needs a new Amount mapping in DS-Mini** (§2, P6-DSMINI-S1). With S1 (the band's RMS) only about 10 dB separates the vowels from the "s", and 4 dB a step crosses it in under three steps: Amount 2 does nothing, Amount 8 is static again. Threshold at 1 dB a step from −8 dB (Range unchanged, −1.8 dB a step) makes the knob smooth: the "s" is cut 2.8, 5.9 and 7.9 dB at Amount 2, 5 and 8, the vowels lose 0.08, 0.21 and 0.48 dB.
3. **The Sibilance and Hiss profiles inherit Shelf's boost** (§2, DS-S2). At the default Amount 5 (−9 dB) the 5 kHz shelf lifts 3-4 kHz by 1.2-1.3 dB and cuts 8 kHz by only 2.1 dB; DS's S2 gives −2.7 dB at 4 kHz and −7.9 dB at 8 kHz.

Python checks are in `dsmini-sound-model.py`, beside this file. It reuses `ds-sound-model.py`'s port of the engine (which reproduces CI's −0.21 dB) on the DS tests' synthetic voice.

## 1. What shapes the sound

| Block | What it does to the sound | Code |
|---|---|---|
| Profile | frequency, width, Band or Shelf, Attack and Release (seven profiles) | `DsMiniProcessor.cpp:12-23` |
| Amount | Threshold = −4 × Amount dB relative (Hiss: −56 + 4 × Amount dBFS), Range = −1.8 × Amount dB | `:96-104` |
| Auto Amount | the profile band's power against the full band's over 2 s moves the working Amount by up to ±3, 2 dB of band share a step from −18 dB | `:404-464` |
| The engine | DS's detector, gain computer, follower and minimum-phase Band or Shelf split, Main L+R, Relative | `ds.md` §1 |
| Profile change | two engines, the new one continuing the old one's state, 50 ms equal-gain crossfade | round 1 §1, 4 |
| Lookahead | Off or 2 ms | `:50` |

## 2. Best-sounding methods

CPU is against Soul Comp at its defaults (48 kHz, 128 samples).

| Block | Ours | Method judged best for sound | Why (who says so) | CPU against ours | Verdict | Source |
|---|---|---|---|---|---|---|
| The engine's detector and Shelf | DS's | DS's S1 and S2 | `ds.md` §2 | none | **should change** (DS-S1, DS-S2) | `ds.md` |
| Amount → Threshold | 4 dB a step, Range 1.8 dB a step | with S1, a Threshold that stays inside the vowel-to-"s" window, Range doing most of the work; T-De-Esser's Intensity "is basically the ratio control" | the knob should move how much the "s" is cut, not where the vowels start being cut | none | **should change** with S1 (DSMINI-S1) | [1], model |
| One knob on a relative detector | as built | the same; Waves Sibilance's simple controls (Threshold, Range, Detection Width) on detection "without affecting other audio elements" | one setting fits loud and quiet takes | | best | [2], [3] |
| Auto Amount | band power share over 2 s | the same measure as S1's (band energy against full band), but slow | it rides the take, S1 the syllable | | fine | round 1 |
| Profile switch | two engines, state continued, 50 ms equal-gain fade | | the engines play correlated audio, so equal gain is right | | best | round 1 |

**What Amount does today.** From the model, Female voice (7 kHz, 1.4 octaves) and Male voice (5 kHz, 1 octave), on the tests' voice (the "s" is noise at 5-9 kHz). Each cell: the "s" cut (4-9 kHz) / the vowels' 4-9 kHz / the share of vowel time cut by more than 1 dB:

| Profile, mapping | Amount 2 | Amount 5 (default) | Amount 8 |
|---|---|---|---|
| Female, as built | −3.0 / −0.97 / 100 % | −7.4 / −2.27 / 100 % | −11.3 / −3.61 / 100 % |
| Female, S1, 4 dB a step lifted 8 dB | 0.0 / 0.00 / 0 % | −5.3 / −0.19 / 24 % | −11.1 / −2.03 / 100 % |
| Female, S1, 2 dB a step lifted 4 dB | 0.0 / 0.00 / 0 % | −1.6 / −0.07 / 7 % | −5.3 / −0.19 / 24 % |
| **Female, S1, 1 dB a step from −8 dB** | −2.8 / −0.08 / 10 % | −5.9 / −0.21 / 26 % | −7.9 / −0.48 / 88 % |
| Female, S1, 1.5 dB a step from −5 dB | −2.4 / −0.08 / 9 % | −5.6 / −0.20 / 25 % | −8.6 / −0.64 / 100 % |
| Male, as built | −2.0 / −1.28 / 100 % | −4.8 / −2.94 / 100 % | −7.2 / −4.52 / 100 % |
| **Male, S1, 1 dB a step from −8 dB** | −1.6 / −0.11 / 9 % | −3.1 / −0.28 / 25 % | −4.4 / −0.79 / 100 % |

The "share over 1 dB" at Amount 5 with S1 is mostly the 60 ms release after each "s", not the vowels' own level. With the steeper mappings the knob jumps from doing nothing to a static cut within a few steps. A gentle Threshold slope with Range carrying the depth keeps Amount meaning "how much of the 's' comes off". The Male profile cuts the tests' "s" less because the bursts sit higher than its band; that's the voice, not the mapping.

The numbers come from a synthetic voice. The mapping's offset (−8 dB here) is S1's offset seen from DS-Mini, and is chosen with it on the user's clips; the slope (1 dB a step) is what this note proposes.

## 3. The leaders' sound

Round 1's leaders (`../ds-mini.md` §4) are the simple modes of the category's leaders; `ds.md` §3 covers Pro-DS, SuprEsser and Weiss.

| Plugin | What people hear | How it's made | Ours |
|---|---|---|---|
| Techivation T-De-Esser (Pro) | "It does sound extremely natural" | documented in outline: Intensity "is basically the ratio control", Sharpness "sets the slope between the de-essed frequency range and the unprocessed frequencies"; lookahead, oversampling [1], [4] | **worse** today on the vowels (static cut); equal in idea with S1 and the new mapping, whose depth grows with the knob as an Intensity does |
| Waves Sibilance | "you can push it hard and it does not lisp or dull the tone" | documented: Organic ReSynthesis; Threshold, Range, Detection Width and Mode [2], [3] | **worse** today; S1 is the cheap step towards it |
| Pro-DS Single Vocal | (round 1) | "splits sibilance from non-sibilance" (`ds.md` [2]) | as DS |
| Logic DeEsser 2 | stock | relative detection | not judged |

## 4. Sound mistakes

Only those round 1 and `ds.md` §4 didn't list.

| Mistake | Why it matters | Ours | Source |
|---|---|---|---|
| A one-knob mapping whose Threshold step is wider than the gap between what's cut and what's kept | the knob goes from nothing to static within a few steps; every setting cuts the vowels | **MISTAKE** today (4 dB a step against a 2.3 dB gap), and again with S1 if the mapping stays (4 dB against 10 dB) | model |

## 5. Proposed items

All are new-instance changes through the engine's next DSP revision (revision 2, shared with DS; P6-CORE-1), so DS-Mini's equivalence with DS (round 1, DSMINI-1) holds at every revision.

**P6-DSMINI-S1. Amount's mapping follows DS's new detector.** Better for everyone. Priority: high, with DS-S1 (it only makes sense with it). Effort: S. CPU: none. No parameter. At revision 2, Threshold = −8 − 1 × Amount dB relative (offset tuned with DS-S1's on the user's clips), Range = −1.8 × Amount as now; Amount 0 still does nothing (Range 0). Hiss keeps its mapping (its detector is unchanged). Auto Amount's ±3 then moves the Threshold ±3 dB and the Range ±5.4 dB. The factory presets' Amounts (3, 4, 5, 7) keep their names: Gentle and Strong still order as before. "Save as Soul DS preset" writes the mapped Threshold as now.
- A/B: the vocal clips of DS-S1 through the Female and Male profiles at Amount 3, 5 and 7, today against revision 2: is there an Amount that takes the "s" off without the vowels losing air, and does the knob grow smoothly?
- Test: on the tests' voice, Female voice at Amount 5: the bursts' 4-9 kHz cut by at least 5 dB with the vowels' 4-9 kHz under 0.4 dB (today −7.4 and −2.27); the "s" cut grows with every step from 1 to 10; test 3 also measures the vowels at 4-9 kHz; the equivalence test at revision 2.

**DS-S2 in DS-Mini.** No item of its own: the Sibilance and Hiss profiles get the true shelf with DS. From the model, the 5 kHz shelf in dB:

| Amount (Range) | 3 kHz | 4 kHz | 5 kHz | 6 kHz | 8 kHz | 10 kHz | 16 kHz |
|---|---|---|---|---|---|---|---|
| 3 (−5.4), as built | +0.8 | +0.9 | +0.4 | −0.3 | −1.9 | −3.1 | −4.9 |
| 3, S2 | −0.6 | −1.5 | −2.7 | −3.7 | −4.8 | −5.2 | −5.4 |
| 5 (−9.0), as built | +1.2 | +1.3 | +0.8 | 0.0 | −2.1 | −4.0 | −7.5 |
| 5, S2 | −1.1 | −2.7 | −4.5 | −6.1 | −7.9 | −8.6 | −9.0 |
| 7 (−12.6), as built | +1.4 | +1.5 | +1.1 | +0.2 | −2.0 | −4.2 | −9.4 |

The Hiss profile's "5.9 dB out of the gaps" (`docs/ds-mini.md`, Wave 2) was measured over 8 kHz; with S2 it takes more between 5 and 10 kHz and no longer lifts 3-4 kHz noise. A/B: the Podcast preset (Sibilance, Amount 5, Lookahead 2 ms) on a spoken clip, and Hiss at Amount 5 on a noisy one.

**Changes to round 1's items from the sound view.**
- DSMINI-2 (Auto Amount from the engine's own band): unchanged, low. With S1 the engine measures band energy, the same kind of value Auto averages, so DSMINI-2 can read S1's band power per chunk instead of a second filter.
- No other change: the profiles, the fade and Auto's ±3 window stay.

## 7. The user's review (8 December 2026)

Approved: DSMINI-S1 (Threshold 1 dB a step from −8 dB, the offset tuned with DS-S1's), built with DS-S1 and DS-S2 in revision 2. Its design note comes first; the sound changes go through section 5's A/B and ABX.

## 6. Sources

1. Bobby Owsinski, "New Music Gear Monday: Techivation T-De-Esser Pro" ("Intensity is basically the ratio control, and Sharpness sets the slope between the de-essed frequency range and the unprocessed frequencies"): https://bobbyowsinskiblog.com/techivation-t-de-esser-pro/
2. Waves, Sibilance user guide (Organic ReSynthesis; Detection Width, Monitor, Threshold, Range, Mode): https://www.waves.com/1lib/pdf/plugins/sibilance.pdf
3. ModWheel, Waves Sibilance vs Renaissance DeEsser (2026) (Sibilance: "you can push it hard and it does not lisp or dull the tone"): https://modwheel.net/compare/sibilance-vs-renaissance-deesser
4. Audio Plugin Guy, review of Techivation T-De-Esser Pro ("It does sound extremely natural!"): https://www.audiopluginguy.com/review-techivation-t-de-esser-pro/
