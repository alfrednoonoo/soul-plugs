# Soul DS: Phase 6 sound review

Round 2 of Phase 6 (`../BRIEF.md`, "Round 2"): sound first, then performance and efficiency. Round 1 (`../ds.md`) is reused for CPU, the hot spots and the list of leaders; its items are referred to by number. Step 3 built DS-1 to DS-6 for every project and DS-11 (Threshold and Range smoothed) at revision 1; DS-7 to DS-10 wait for step 6. Soul DS-Mini runs the same engine (`fancy::dsp::DeEsser`), so everything here applies to it too; its own review follows. Notes only: nothing here is approved or built.

The three findings that matter most:

1. **The detector can barely tell a vowel from an "s"** (§2, P6-DS-S1). It compares the band's *peak*, held 1 ms and then falling at only 20 dB/s, with the full band's 50 ms *RMS* (`DeEsser.cpp:562-583`). A voice's buzz puts a sharp peak in the band on every period, and the slow fall keeps the highest one, so on the tests' own voice the vowels read within 2.3 dB of the "s" (90th percentile of vowels against 10th of the "s"). At the defaults the vowels are cut by the full 12 dB all the time, so DS acts as a fixed bell at 6.2 kHz. CI's test passes (vowels −0.21 dB) only because it measures them full band; their 4-9 kHz is −2.6 dB. Measuring the band's RMS over 5 ms widens the gap to 9.6 dB (16.3 at 24 dB/oct). For the same 6 dB of cut on the "s", the vowels lose 0.23 dB of 4-9 kHz instead of 0.97.
2. **Release does nothing** (§2, S1). The detector's level falls at 20 dB/s whatever Release says, so after an "s" the cut stays over 1 dB for more than 400 ms at Release 5, 60 or 200 ms. Black Rooster's guide: "anything much past 150 ms starts to bleed into the next sound". With S1 the cut is under 1 dB 25 ms after the "s" at Release 5 ms and 154 ms after it at the default 60 ms.
3. **Shelf mode boosts below Freq and barely cuts above it** (§2, S2). Its cut is `x + (g − 1)·HP₂(x)` (`:841`, `:850`), and the 2nd-order high-pass's phase defeats the subtraction. At Freq 6.2 kHz and a 12 dB reduction it gives +1.5 dB at 5 kHz, −0.4 dB at 8 kHz and −8 dB at 16 kHz. The Harsh cymbals preset (8 kHz, −6 dB) lifts 6 kHz by 1.0 dB while it acts. An SVF high shelf costs the same and lands half its depth at Freq. Linear phase's Shelf is already right.

Python checks are in `ds-sound-model.py`, beside this file: a line-by-line port of the detector, gain computer, follower and Band split at the defaults, run on the tests' synthetic voice (`tests/DeEsserSignals.h`). It reproduces CI's `ds default` figure for the vowels, −0.21 dB.

## 1. What shapes the sound

In signal order. `fancy-core/src/DeEsser.cpp` unless named. Round 1 §1 has the full block list with costs.

| Block | What it does to the sound | Code |
|---|---|---|
| Detector source | L+R (louder channel), Mid, Side, L, R or sidechain | `:529-538` |
| Detector filter | 2nd-order band-pass at Freq with Width (Shelf: high-pass), 1, 2 or 4 stages | `:545-555` |
| Detector level | the filtered peak in dB, held 1 ms, then falling 20 dB/s (`:111-112`) | `:562-575` |
| Relative reference | the source's full-band mean square over 50 ms, floor −60 dB; level = peak − reference | `:577-583`, `:113` |
| Link | the louder of the two levels | `:594` |
| Gain computer | 8:1 with a 6 dB knee, at most Range | `:602` |
| Follower | Attack and Release in dB (Hiss swaps them) | `:603` |
| Lookahead | the audio waits 0, 1, 2 or 5 ms; the detector doesn't | round 1 §1, 11 |
| Split, Band | a bell whose Q widens with the cut, so Width marks the half-depth points (the SVF bell) | `:255-262`, `:845-850` |
| Split, Shelf | `x + (g − 1)·HP₂(x)` | `:841`, `:850` |
| Linear phase | complementary FIR bands, the cut band times the gain | `:786`, round 1 §1, 13 |
| Wide | the whole signal times the gain | `:850` |
| Low band (Dual) | a second detector and bell, the same level method, cut after the High band | `:613-688` |

## 2. Best-sounding methods

CPU is against Soul Comp at its defaults (48 kHz, 128 samples). DS at its defaults was 0.743 % before step 3 and 0.546 % after it in the same run (round 1, DS-1 *As built*).

| Block | Ours | Method judged best for sound | Why (who says so) | CPU against ours | Verdict | Source |
|---|---|---|---|---|---|---|
| Detector level | band peak, 1 ms hold, 20 dB/s fall, against a full-band RMS | the band's energy over a few ms (RMS), as the reference; Weiss DS1-MK3 measures peak *and* RMS with a variable averaging time; Pro-DS's Single Vocal "splits sibilance from non-sibilance" | a peak against an RMS reads the voice's buzz as sibilance; the slow fall keeps the cut on after the "s" | the same: one `log10` per detector per sample, the hold and fall go | **should change** (S1) | [1], [2], model |
| Release | set by the 20 dB/s fall, not by Release | Release sets the end; a short release so the next syllable keeps its top ("much past 150 ms starts to bleed"); Weiss picks a faster release after a short peak | the lisp and "head cold" | none | **should change** (with S1) | [2], [3], model |
| Shelf cut | `x + (g − 1)·HP₂(x)`: +1.5 dB below Freq, little cut above it | a high shelf: LP + √g·k·BP + g·HP, corner moved by g^¼ | a cut must not boost; Width-free Shelf should still have its half-depth point at Freq | the same filter, coefficients cached as the bell's | **should change** (S2) | model |
| Band cut | SVF bell, Q widened by √g so Width marks half-depth | the same; SuprEsser: "as long as you keep the band … as narrow as possible, even large amounts of gain reduction … fail to produce lisping" | | | best | [4] |
| Gain computer | 8:1, 6 dB knee, Range cap | the same (Pro-DS: Threshold to −inf with Range sets one depth for every sibilant in Single Vocal) | | | best | [5] |
| Relative threshold | level − 50 ms full-band RMS | SuprEsser's Auto Level Tracking: the threshold follows the signal "so the same amount of gain reduction is applied to sibilant sounds regardless of the signal level" | | | best in concept; S1 makes the two sides comparable | [4] |
| Lookahead | Off by default; 1, 2, 5 ms | Pro-DS to 15 ms | on the tests' bursts (which start at once) the first 10 ms are cut 3.8 dB as built, 2.7 with S1, 3.9 with S1 and 2 ms | none | fine; S4 (taste) | [5], model |
| Linear phase | complementary bands | SuprEsser's linear-phase band split, praised by SOS | | round 1 DS-1 | best | [4] |
| Wide | whole-signal gain | SOS: whole-signal de-essers "can make vocalists sound as though they are lisping" | an option, Split by default | | fine | [4] |

**The detector (should change, S1).** The level is the band's peak in dB, held for 1 ms, then falling at most 20 dB per second (`:562-575`). In Relative mode it's compared with the source's full-band RMS over 50 ms (`:577-583`). This mixes two measures. A sustained "s" is noise, so its band peak is a few dB over its own RMS. A vowel is a pulse train: each glottal period rings the band-pass, and a peak detector that falls 0.13 dB in one 150 Hz period keeps the highest of them. On the tests' voice (the vowels' 6.2 kHz band 17.8 dB under their full band, the "s" 10 dB over the vowels' band in the detector), the relative levels are:

| Detector | Vowels, median / 90th pct | "s", median / 10th pct | Gap | Threshold for a 6 dB cut on the "s" | Vowels' 4-9 kHz lost | First 150 ms after an "s" |
|---|---|---|---|---|---|---|
| As built | −1.0 / +1.8 dB | +6.2 / +4.1 | 2.3 dB | −4.0 dB | −0.97 dB | −1.65 dB |
| Peak falling at 200 dB/s | −1.4 / −0.9 | +4.6 / +2.5 | 3.4 | | | |
| As built, 24 dB/oct | −2.6 / +0.8 | +4.9 / +2.7 | 1.9 | | | |
| **S1: band RMS over 5 ms** | −17.6 / −16.5 | −4.4 / −6.8 | **9.6** | −15.0 | **−0.23** | −0.99 |
| S1, 24 dB/oct | −26.2 / −24.4 | −5.6 / −8.1 | 16.3 | −16.1 | −0.20 | −0.95 |
| S1, full band over 5 ms too | −18.0 / −17.3 | −1.9 / −2.2 | 15.0 | −12.1 | −0.17 | −0.81 |

A faster fall alone barely helps (3.4 dB): the peak measure is what reads vowels as sibilance, not the fall. Two side effects follow:

- **At the defaults DS is a static EQ on this voice.** Threshold −28 dB is far under the vowels' +1.8 dB, so they're cut by the full Range (12 dB) all the time. The "s" gets the same 12 dB (−6.66 dB full band). The vowels' 4-9 kHz is −2.60 dB, which the test (`tests/DsTests.cpp:60-71`) can't see, as it measures them full band (−0.21 dB). A real voice's vowels may sit lower in the band than this sawtooth's. Whether DS's GR returns to zero between sibilants at the defaults on the user's clips is the first thing the A/B should look at (the history display shows it).
- **Release can't act.** At the 6 dB setting above, the cut stays over 1 dB for more than 400 ms after the "s" at Release 5, 60 or 200 ms. With S1 it's under 1 dB after 25, 154 and over 400 ms.

Round 1 §5 judged the slow fall "fine by design: … holds through a sibilant". From the sound side that verdict changes: the follower's Release is the place to hold a cut, and the detector's fall overrides it.

The levels S1 reads are lower than today's (−15 against −4 dB for the same cut here), so a saved Threshold would mean something else. Since S1 reaches new instances only, through revision 2, old projects keep both the detector and their Threshold's meaning. For new ones, S1 needs a fixed offset in the level, or new default and preset Thresholds. The offset is chosen on the user's clips so the default cuts sibilants and lets the vowels through. Learn works unchanged: it takes a percentile of whatever the level is.

**Shelf (should change, S2).** `x + (g − 1)·HP₂(x)` is a shelf only for a 1st-order high-pass. A 2nd-order one is 90° out of phase with the input at Freq and near 180° well below it, so the subtraction adds. In dB, on the digital SVF:

| Freq, reduction | 3 kHz | 4 kHz | 5 kHz | 6 kHz | 8 kHz | 10 kHz | 12 kHz | 16 kHz |
|---|---|---|---|---|---|---|---|---|
| 6.2 kHz, −12, as built | +1.0 | +1.4 | +1.5 | +1.2 | −0.4 | −2.4 | −4.4 | −8.0 |
| 6.2 kHz, −12, S2 | −0.7 | −1.9 | −3.7 | −5.6 | −8.9 | −10.7 | −11.5 | −11.9 |
| 6.2 kHz, −24, as built | +1.3 | +1.8 | +1.9 | +1.7 | +0.1 | −2.0 | −4.3 | −9.1 |
| 8 kHz, −6 (Harsh cymbals), as built | +0.4 | +0.7 | +0.9 | +1.0 | +0.5 | −0.7 | −2.0 | −4.3 |
| 8 kHz, −6, S2 | −0.1 | −0.3 | −0.7 | −1.3 | −3.0 | −4.5 | −5.4 | −5.9 |

So Shelf, and Hiss mode (which uses it), turn up the 3-6 kHz presence region while they act and leave most of the cut over 12 kHz. S2 is the SVF high shelf: the same `tick` with its outputs mixed as LP + √g·k·BP + g·HP, its frequency moved by g^¼ so its half depth in dB lands at Freq (−6.0 dB at 6.2 kHz for −12). The detector keeps its high-pass. The coefficients depend on the gain, so they're built per sample while it moves and cached as the bell's are (P6-DS-3). Wide and Linear phase are unchanged.

## 3. The leaders' sound

Round 1's leaders (`../ds.md` §4), plus two praised mainly for their sound. "Ours" judges sound, not features.

| Plugin | What people hear | How it's made | Ours |
|---|---|---|---|
| FabFilter Pro-DS | the usual first pick (round 1) | documented: Single Vocal "splits sibilance from non-sibilance"; Allround triggers on the band and Threshold alone; with Single Vocal and Threshold at −inf "all sibilance will then be reduced by (roughly) the same amount"; lookahead to 15 ms [5] | **worse** at telling sibilance from vowels (S1; round 1 DS-8 for a classifier); equal on Split and Linear phase |
| Waves Sibilance | transparent (round 1) | waveform analysis, not a band (vendor, round 1) | not judged |
| iZotope Nectar / RX | in most lists (round 1) | spectral (round 1) | missing (round 1 DS-10) |
| soothe2 | (round 1) | resonance suppression | Soul FIR's Resonance mode |
| Renaissance DeEsser, T-De-Esser, Logic, Cubase | budget and stock picks (round 1) | band detector and threshold | not judged |
| **Sonnox Oxford SuprEsser** (sound) | SOS: "the quality of de-essing is as good as it gets … even large amounts of gain reduction on sibilant sounds fail to produce lisping artifacts", "the best de-esser plug-in I've come across" | documented: a modified Oxford Dynamics compressor with linear-phase band-pass and band-reject filters; Auto Level Tracking moves the threshold with the signal level; a Mix of band and wide cut [4] | equal in concept (Relative, Linear phase, a narrow band); **worse** in the detector (S1) |
| **Weiss DS1-MK3** (sound) | "one of the smoothest best sounding classy De-essers available in plugin form"; for "the most difficult de-essing, the Weiss DS1-MK2 works the best for me" | documented: the peak supplemented by an RMS measure with variable averaging (peak alone by default); release chosen by the peak-to-RMS ratio, "after short duration peak the faster release"; a release delay; linear-phase crossovers; up-sampled sidechain [1], [6], [7] | **worse**: peak only, a fixed slow fall (S1); program-dependent release missing (S3) |

## 4. Sound mistakes

Only those round 1 didn't list.

| Mistake | Why it matters | Ours | Source |
|---|---|---|---|
| A peak detector compared with an RMS reference | a voiced vowel's band is peaky (one ring per period), so it reads close to an "s" and is cut too | **MISTAKE** `DeEsser.cpp:562-583` | model |
| A detector that falls slower than Release | the cut stays into the next syllable whatever Release says: the lisp, "head cold" | **MISTAKE** `:111-112`, `:571-574` | [3], model |
| A shelf cut made by subtracting a 2nd-order high-pass | a boost below the corner, a shallow cut above it | **MISTAKE** `:841`, `:850` | model |
| Judging collateral full band | a Split cut can take 2.6 dB of a vowel's top while the full band moves 0.2 dB | the vowels test (`tests/DsTests.cpp:60-71`) | model |

## 5. Proposed items

All are new-instance changes through DS's next DSP revision (revision 2; P6-CORE-1), shared by DS-Mini, unless they add a parameter. Each goes through section 5 of `docs/phase6.md` (A/B, then blind ABX).

**P6-DS-S1. The detector measures the band's energy, and Release sets the end.** Better for everyone. Priority: high. Effort: M (the level, the offset and the tests). CPU: none (one `log10` per detector per sample, as now; the hold and fall go). No parameter. The band's mean square over 5 ms (one pole, as the reference) in dB, against the 50 ms reference as now, with a fixed offset chosen on the user's clips (see §2). The High and Low bands both; Hiss keeps its own detector. Variants for the design note to A/B: a 5 ms full-band reference too (gap 15.0 dB; this is round 1's DS-8 in its cheapest form, a band-to-full ratio over a few ms), and 24 dB/oct with S1. Lookahead isn't changed; S4 covers the onset.
- A/B: three vocal clips (a bright female voice, a male voice, a fast rap or spoken part), at the defaults and after Learn, today against S1. First look at today's history display at the defaults: if the reduction doesn't return to zero between sibilants, that's the static cut of §2. Listen to the syllable after each "s" and to the vowels' air.
- Test: on the tests' voice, a 6 dB cut on the bursts' 4-9 kHz with the vowels' 4-9 kHz under 0.4 dB (today 0.97 dB at the same cut); the cut under 1 dB within 40 ms after a burst at Release 5 ms (today over 400 ms); the vowels test measures 4-9 kHz as well as full band; revision 1 renders as v1.7.4.

**P6-DS-S2. Shelf is a shelf.** Better for everyone. Priority: high. Effort: S. CPU: none (the same SVF; coefficients rebuilt only while the gain moves, as the bell's). No parameter. Minimum-phase Shelf and Hiss: LP + √g·k·BP + g·HP, frequency moved by g^¼. Linear phase and Wide unchanged.
- A/B: the Harsh cymbals preset on an overhead or drum bus; a bright vocal in Shelf at Range −12; Hiss mode on a dialogue clip with room noise.
- Test: Freq 6.2 kHz, a steady −12 dB: no frequency above +0.1 dB, −6 ± 0.5 dB at Freq, within 0.5 dB of −12 at 16 kHz.

**P6-DS-S3. A faster release after a short sibilant (Weiss's program-dependent release).** Taste. Priority: low. Effort: M. Needs approval (a parameter or a mode). CPU: one more envelope per detector, under 2 % of DS. After S1, the release could be faster when the band's peak-to-RMS ratio says the event was short (a "t" or a short "s"), as the DS1-MK3 does [1]. Only worth modelling once S1 has been heard.
- A/B: a fast rap vocal, Release 60 ms, with and without.

**P6-DS-S4. Lookahead 1 ms by default for new instances.** Taste. Priority: low. Effort: S. Needs approval (a default changes, and 48 samples of latency at 48 kHz). CPU: none. With S1 the first 10 ms of an abrupt burst is cut 2.7 dB against 3.8 dB today; 1 ms gives 3.4 dB and 2 ms gives 3.9 dB. Real sibilants rise more slowly than the tests' bursts, so the A/B decides.
- A/B: the vocal clips of S1, S1 with Lookahead Off against 1 ms.

**Changes to round 1's items from the sound view.**
- Round 1 §5's "too-slow detector release … fine by design" is reversed: the 20 dB/s fall is S1's second half.
- DS-8 (the Single Vocal classifier): its cheapest form, a band-to-full-band ratio over a few ms, is S1's variant. The full classifier stays low until S1 is heard.
- DS-7 (Lookahead to 15 ms), DS-9 (oversampling in Wide) and DS-10 (spectral mode) are unchanged: low.

## 7. The user's review (8 December 2026)

All four approved: S1 (the band's energy over 5 ms; offset chosen on the user's clips), S2 (a real SVF shelf for Shelf and Hiss), S3 (program-dependent release, modelled after S1 is heard) and S4 (Lookahead 1 ms by default for new instances, if the A/B agrees). DS-Mini shares S1 and S2. Each gets its design note first; the sound changes go through section 5's A/B and ABX.

## 6. Sources

1. Softube, Weiss DS1-MK3 user manual (peak and RMS detection with variable averaging, peak by default; release chosen by the peak-to-RMS ratio, "after short duration peak the faster release"; release delay; linear-phase crossovers): https://www.softube.com/us/user-manuals/weiss-ds1-mk3
2. FabFilter, Pro-DS help, basic controls (Single Vocal "splits sibilance from non-sibilance"; Allround triggers on the band and Threshold alone): https://www.fabfilter.com/help/pro-ds/using/basiccontrols
3. Black Rooster Audio, "De-Essing Without the Lisp" (A. Kirchner, 24 October 2026: release "much past 150 ms starts to bleed into the next sound"; sibilants 8-12 dB over the vowels in one line, 4 dB in the next; too wide a band takes the vowels' air): https://blackroosteraudio.com/en/blogreader/de-essing-without-the-lisp-what-actually-works-on-a-harsh-vocal
4. Sound On Sound, Sonnox Oxford SuprEsser review (P. White, September 2008: linear-phase band-pass and band-reject; Auto Level Tracking; "even large amounts of gain reduction … fail to produce lisping artifacts"; whole-band de-essers "can make vocalists sound as though they are lisping"): https://www.soundonsound.com/reviews/sonnox-oxford-supresser
5. FabFilter, Pro-DS online help (round 1 [1]; lookahead to 15 ms, Threshold to −inf in Single Vocal): https://www.fabfilter.com/help/pro-ds
6. AudioSEX forum, "Softube Weiss DS1-MK3", page 3 ("one of the smoothest best sounding classy De-essers available in plugin form"): https://audiosex.pro/threads/softube-weiss-ds1-mk3.33912/page-3
7. ProSoundWeb (REP) forum, "Mastering De-Esser?" ("For the most difficult de-essing, the Weiss DS1-MK2 works the best for me"): https://repforums.prosoundweb.com/index.php?topic=17780.0
