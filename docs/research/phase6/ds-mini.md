# Soul DS-Mini: Phase 6 DSP review

Code read: `plugins/dsmini/src/DsMiniProcessor.cpp` (profiles, Amount mapping, the two-engine profile fade, Auto Amount) and the shared engine `fancy-core/src/DeEsser.cpp`, reviewed in full in `ds.md`. Design note: `docs/ds-mini.md` (decisions 1 to 4, tuning, Wave 1 Auto Amount, Wave 2 Hiss profile). CPU: `docs/measurements/ds-mini.txt` (run 42915095422: defaults 0.576 %, 1.29x Comp, 0.984x Soul DS at the same settings). DS-Mini is DS's engine behind one knob, bit-identical to DS at the mapped settings (`ds-mini.txt`: "every profile at Amount 2, 5 and 8 bit-identical"), so **every engine finding in `ds.md` applies here unchanged** and is not repeated; this file covers what DS-Mini adds.

## 1. What ours does

| # | Block | Where | Cost / latency |
|---|---|---|---|
| 1 | Amount → Threshold and Range: −4 × Amount dB relative and −1.8 × Amount dB (Hiss: −56 + 4 × Amount dBFS absolute), rounded as DS's parameters round them | `DsMiniProcessor.cpp:147-152`; `docs/ds-mini.md` "Profiles and Amount", "Rounding like Fancy DS" | per block |
| 2 | Auto Amount (Wave 1): its own SVF per channel at the profile's band, band power and full power over 2 s, the working Amount moved up to ±3 around the knob | `updateAutoAmount` in `DsMiniProcessor.cpp` | 1 SVF tick per channel per sample while on; an `exp` per block |
| 3 | The engine (`fancy::dsp::DeEsser`): minimum-phase split only (DS-Mini never uses Linear phase or Dual band), Main L+R detector, Relative threshold | `ds.md` §1 | 0.576 % at defaults |
| 4 | Profile change: a second engine takes over the running one's state (`DeEsser::continueFrom`: filters, followers, levels and the delay lines, copied without allocating), gets the new profile, and the two are crossfaded over 50 ms at equal gain | `DsMiniProcessor.cpp` `processAudio`; `DeEsser.cpp:174-203` | 2x the engine for 50 ms; a one-off copy of about 60 KB of delay lines at 48 kHz |
| 5 | Latency: 0, or 96 samples with Lookahead 2 ms (`ds-mini.txt`); re-reported when it changes | end of `processAudio` | |

`ScopedNoDenormals` at the top of `processAudio`.

## 2. Usual and best methods

| Block | Ours | Usual method | Best known method | Verdict | Source |
|---|---|---|---|---|---|
| One-knob mapping | Amount sets Threshold and Range together on a relative detector | one "intensity" knob driving threshold (T-De-Esser, Waves Sibilance's simple view) | the same, on a level-independent (relative) detector so one setting fits loud and quiet takes | best | [1], [2] |
| Profile switch | two engines, state continued, 50 ms equal-gain crossfade | parameter jump or a crossfade from silence | ours (the new engine starts from the old one's state, so nothing over-cuts during the fade) | best | `docs/ds-mini.md` decision 2 |
| Auto Amount | band-to-full power ratio over 2 s moves the working value | Pro-DS's Single vocal detection (inferred: per-frame classification); T-De-Esser's automatic behaviour (vendor wording) | ours is a slow level ride; frame-level detection is DS's P6-DS-8 | fine | [3] |
| Auto Amount's filter | a separate SVF at the profile's centre frequency, duplicating the engine's detector filter | | read the engine's own filtered band power | fine; small (§3 b) | |
| Amount smoothing | none: Threshold and Range move in steps | | smoothed like every continuous parameter | **should change** (`ds.md` P6-DS-11) | `CLAUDE.md` §4 |

## 3. Performance

| # | Hot spot | Where | Estimated gain | Output |
|---|---|---|---|---|
| a | Every engine item of `ds.md` §3 (gain `pow` at 0 dB and twice when linked, the meter's double `pow`, history `log10`, bell coefficients per sample, design every 16 samples, `%`, mono) | `DeEsser.cpp` | the same as DS: at defaults most of the 2 + 2 `pow`, 2 `log10` and 2 `sqrt` per sample are removable | bit-exact (audio), as in DS |
| b | Auto Amount ticks its own SVF per channel per sample, at the same frequency and Q as the engine's detector (Band) or shelf | `updateAutoAmount` | 2 SVF ticks per sample while Auto is on; the engine could export its detector band's power per chunk | changes the Auto ride slightly (the engine's filter is smoothed and may have more stages), so changes output with Auto on |
| c | At Amount 0 the engine still runs its whole detector and split (Range 0 gives a gain of exactly 1) | `DeEsser.cpp:471-479` | the detector must keep running so that turning Amount up continues from a real state; nothing to skip beyond `ds.md` P6-DS-2 | |
| d | The profile fade's state copy (`continueFrom`) copies whole delay lines including the Linear-phase raw and gain lines DS-Mini never uses | `DeEsser.cpp:195-198` | a one-off copy per profile change; harmless | |

## 4. The leaders

The category's leaders are in `ds.md` §4. For a one-knob de-esser the relevant ones are the simple modes:

| Plugin | Why most used | What sets it apart | How | Ours |
|---|---|---|---|---|
| Techivation T-De-Esser (free) | the usual free pick [1], [2] | one Intensity knob, Sharpness, few settings | documented by Techivation (not fetched) | equal, with profiles for instruments it lacks |
| Waves Sibilance / Sibilance-Live (paid) | highly rated [2] | detection without setting a band | documented in outline by Waves [3] | different: ours chooses the band by profile |
| FabFilter Pro-DS Single vocal (paid) | first in the roundups [2] | "intelligent" detection for one voice | documented as a mode, method not documented [4] | ours: Relative threshold and Auto Amount; frame classification is P6-DS-8 |
| Logic DeEsser 2 (stock) | Logic's | Relative detection, few controls in its basic view | documented by Apple (not fetched) | equal |

## 5. Common mistakes

| Mistake | Why it matters | Ours | Source |
|---|---|---|---|
| A one-knob mapping on an absolute threshold | the knob's meaning changes with the take's level | OK: relative (Hiss: absolute by design, it is about the gaps) | `docs/ds-mini.md` |
| Preset or profile switch as a parameter jump | clicks | OK: two engines, 50 ms fade; largest step 1.605 against the input's 1.851 (`ds-mini.txt`) | |
| A switch fade whose new engine starts from silence, so it over- or under-cuts during the fade | level bump | OK: `continueFrom` carries the state | |
| Amount (Threshold and Range) not smoothed | zipper while automating or while Auto rides | **MISTAKE**, through the engine: `ds.md` P6-DS-11 | `CLAUDE.md` §4 |
| Non-finite input poisoning the filters | permanent silence | **MISTAKE**, through the engine: `ds.md` P6-DS-4 | |
| Auto ride without bounds | the knob loses meaning | OK: ±3 around the knob (Wave 1 decision A) | |

## 6. Proposed Phase 6 items

DS-Mini gets every engine item of `ds.md` automatically (P6-DS-2, -3, -4, -5, -6 and -11; P6-DS-1 doesn't apply, as DS-Mini has no Linear phase). Its own:

**P6-DSMINI-1. Check the engine items against DS-Mini's equivalence test.** Kind: correctness (verification). Priority: high, with the DS items. Effort: S. The test "every profile at Amount 2, 5 and 8 bit-identical to Fancy DS at the mapped settings" and test 1 ("six earlier profiles render exactly as on the v1.7.0 engine") must pass after each engine change; the output-changing ones (P6-DS-11) need DS-Mini's DSP revision to follow DS's, so both stay equivalent for new and old projects alike. Test: as named.

*As built* (1 December 2026): DS-Mini's processor runs `DeEsser::latestDspRevision` for new instances and passes `getDspRevision()` in every engine's targets, so DS-Mini's revision 1 is DS's and the two stay equivalent at both revisions. "Each profile sounds exactly like Fancy DS" and "six earlier profiles render as on the v1.7.0 engine" still pass. `tests/DsMiniP6Tests.cpp`: a fresh instance is revision 1 and a v1.7.4 state revision 0; with the Amount still, revision 1 renders as revision 0; with Auto Amount on they differ, and cut the louder bursts within 0.3 dB of each other; NaN and infinity in the input render as zeros there.

*A/B step 1* (5 December 2026: FancyBench `revisions`, build of run 46702352700, on the user's eight clips; figures are the difference's worst 400 ms window against the signal, where step 1 of section 5's rule needs −60 dB or lower): DS-11 through Amount: gliding 0 to 100 over 4 s, **inaudible** only on the bass, worst window −43.5 to −65.5 dB; over 0.5 s, **may be heard** on all eight, −27.5 to −51.8 dB. Levels within 0.007 dB. Steps 2 and 3 (`difference.wav`, then ABX) are the user's.

*A/B steps 2 and 3* (6 December 2026, the user, Lacinato ABX, `old.wav` against `new-matched.wav`, 16 trials, 12 or more right = heard): the break: 6/16 (p = 0.89), **not heard**, so the improvement ships.

**P6-DSMINI-2. Auto Amount from the engine's own detector band.** Kind: performance. Priority: low. Effort: S. **Changes output** with Auto on (old path kept). §3 b. Expected: 2 SVF ticks per sample while Auto is on. Test: Wave 1 tests 2 and 3 still pass.

*Not in step 3* (1 December 2026): it changes the sound with Auto Amount on; step 5.

No other item: the one-knob design, the profile fade and the mapping are already the best known way, and the user decided that settings needing DS's controls stay in DS (`docs/enhancements.md` §12).

## 7. Sources

1. Rysup Audio, best free de-esser plugins 2026: https://rysupaudio.com/blogs/news/best-free-de-esser-plugins-2026
2. Produce Like A Pro, the best de-esser plugin (free and paid): https://producelikeapro.com/blog/best-de-esser-plugin/
3. Waves Sibilance (product page): https://www.waves.com/plugins/sibilance
4. FabFilter Pro-DS product page: https://fabfilter.com/products/pro-ds-de-esser-plug-in
