# Soul Limit: Phase 6 sound review

Round 2 of Phase 6 (`../BRIEF.md`, "Round 2"): sound first, then performance and efficiency. Round 1 (`../limit.md`) is reused for CPU, the hot spots and the list of leaders; its items are referred to by number. Notes only: nothing here is approved or built.

The three findings that matter most:

1. **Auto release does the opposite of what it says after a short peak** (§2, P6-LIMIT-S1). The manual says it "speeds it up for short peaks" (`docs/limit-manual.md:11`). After an isolated 2 ms peak 10 dB over, the model's gain dips again, crawls back on the slow path, and is still 4.3 dB down 374 ms later. Then it **jumps 3.8 dB within a millisecond**, when the weight's 20 ms average falls under the code's 1e-9 floor. With Auto off, the same peak is back within 1 dB after 151 ms. Auto release is on by default, so this is the default sound after every isolated hit that follows quiet material.
2. **Auto release counts a drum pattern as sustained** (§2, S2). On a drum loop with bass it keeps the gain down between hits, so the output is 8.0 dB quieter than with Auto off at the same ceiling (0.4 dB less with S1's candidate fix). Leaders' auto releases are documented as recovering fast after transients.
3. **Bass distorts with Auto release off, and under kicks with it on** (§2, S3). The hold is only the lookahead window (2 ms), shorter than half a bass cycle. With Auto off, a 40 Hz tone at 10 dB of reduction has −26 dB of THD (5 %). A 12 ms hold, as in Signalsmith's reference limiter, takes it under −100 dB and costs 0.04-0.6 dB of loudness.

Python checks are in `limit-sound-model.py`, beside this file. It imports round 1's line-by-line port of the shared limiter's linked path (`../limit-model.py`) at the base rate with sample peaks, Limit's defaults (Clean, Lookahead 2 ms, Release 80 ms, Auto release on), at 48 kHz.

## 1. What shapes the sound

In signal order. `plugins/limit/src/LimitDsp.cpp` unless named; the core is `fancy-core/include/fancy/dsp/TruePeakLimiter.h`. Round 1 §1 has the full block list with costs.

| Block | What it does to the sound | Code |
|---|---|---|
| Input gain (−Threshold), DC filter | drive into the limiter | `:356-361`, `:400-404` |
| Bands 2-4 | LR split, each band limited 3 dB under the ceiling on its own, then summed | `:590-645` |
| Oversampling (4x minimum phase by default) | the clipper and limiter run at the high rate | `:117-140` |
| Clipper (off by default) | linear to 6 dB under its ceiling, then a quadratic knee reaching it 3.5 dB over the knee's start | `:668-679` |
| Hold | a sliding minimum over the Lookahead window only (default 2 ms) | `TruePeakLimiter.h:387` |
| Release | one-pole toward 1 in linear gain (default 80 ms; Dense halves it), or Linear | `TruePeakLimiter.h:389-392`; `LimitDsp.cpp:34-36` |
| Auto release (on by default) | a second path: a 30 ms hold and a release at 8 × Release (640 ms at the defaults), blended in by `sustained / recent`, the depth's 300 ms average over its 20 ms average, clamped to 0-1, and 0 once `recent` is under 1e-9 | `TruePeakLimiter.h:394-410`, `:97-99`; `LimitDsp.cpp:36` |
| Attack shape | three cascaded boxes over the window (Clean, Dense) or two over its last 60 % (Punchy) | `TruePeakLimiter.h:413-425` |
| True-peak guard | 1 ms window, 50 ms release, after the downsampler | `:51-63`, `:484-501` |
| Dither | TPDF, plain or (1 − z⁻¹)² shaped, now after Output (P6-LIMIT-4) | `:278-308` |

## 2. Best-sounding methods

CPU is against Soul Comp at its defaults (48 kHz, 128 samples), or Limit's own rows (round 1 §1, P6-LIMIT-5).

| Block | Ours | Method judged best for sound | Why (who says so) | CPU against ours | Verdict | Source |
|---|---|---|---|---|---|---|
| Auto release after a short peak | slow path chosen *after* the peak (the 20 ms average falls faster than the 300 ms one, so the ratio passes 1); a 3.8 dB jump at about 375 ms | program-dependent release that is fast after transients and slow for sustained reduction: Waves ARC, Weiss's crest-chosen release, Pro-L 2's styles | the point of an auto release is less distortion on sustained material without pumping after hits; a step of several dB in a millisecond is a click | none (a latched weight is one compare) | **should change** (S1) | [1], [2], [3], model |
| What counts as sustained | regular hits every 250 ms keep the 300 ms average up: the loop is 8 dB quieter than Auto off | a crest-factor test, as Weiss: peaks well above the RMS are transients however often they come | | one one-pole per channel | **should change** after S1, by A/B (S2) | [2], model |
| Hold | the Lookahead window only (2 ms) | attack, hold and release separate; Signalsmith's example limiter holds 15 ms past a 5 ms attack | a hold longer than half a bass cycle stops the gain following the waveform: 40 Hz THD −26 → −148 dB (Auto off), bass under a kick −58 → −91 dB (Auto on) | none: the sliding minimum spans window + hold (a longer ring) | **should change** (S3) | [4], model |
| Release domain | one-pole in linear gain (deep reductions release faster in dB, then slow near 0 dB), or Linear | same idea as an opto "putting on the brakes" near 0 dB | | | best | [5] |
| Attack shape | cascaded boxes within the window | the same (Signalsmith) | smooth gain with no overshoot | | best | [4] |
| Styles | Clean, Punchy, Dense | Pro-L 2's eight, each "highly program-dependent": Transparent, Punchy, Dynamic, Allround, Aggressive, Modern (the default, "very high loudness" and "extremely clean"), Bus, Safe ("no distortion ever") | the leader's users pick a style per genre | | fine; a Safe style is cheap once S3 exists (S5) | [1], [6] |
| Transients | the attack is tied to the window (LIMIT-9) | let transients through or emphasise them: Pro-L 2 Dynamic, Ozone's transient emphasis, Elevate's per-band transient emphasis | reviewers praise "preserving the original punch" | | **taste**, raised to medium (LIMIT-9) | [1], [7] |
| Multiband | each band limited on its own 3 dB under the ceiling | coupled bands: Elevate's Adaptive Gain gives more reduction to bands near their limit, its Adaptive Speed sets times per band; Ozone IRC 5 cuts the bands causing the peak | Elevate makes mixes louder "with minimal artifacts" | LIMIT-10's estimate | **taste**, raised to medium (LIMIT-10) | [7], round 1 [10] |
| Clipper | quadratic knee, fixed shape | Elevate: a Shape control from soft saturation to hard clipping; Pro-L 2 Aggressive is "near-clipping" | | none | **taste** (S6) | [7], [1] |
| Oversampling, true peak, dither | 4x, guard after the filters; TPDF and (1 − z⁻¹)² | as round 1 | | | fine (LIMIT-8 unchanged) | round 1 |

**Auto release (should change, S1).** `Pipeline::step` (`TruePeakLimiter.h:394-410`) blends a slow path in by `weight = clamp(sustained / recent)`, where `sustained` and `recent` are 300 ms and 20 ms averages of the reduction depth. During a short peak, `recent` rises faster, so the weight is small, as intended. But once the peak has passed, the depth is 0 and both averages decay, `recent` faster. So `sustained / recent` passes 1 and the weight goes to 1 for the whole release. The slow path (30 ms hold, 640 ms release) then sets the gain. The model, after one 2 ms peak 10 dB over a quiet pad:

| After the deepest point | 5 ms | 20 ms | 100 ms | 200 ms | 374 ms | 375 ms | 376 ms |
|---|---|---|---|---|---|---|---|
| Gain, Auto on (default) | −9.5 dB | −7.4 dB | −8.4 dB | −6.6 dB | −4.3 dB | −0.6 dB | −0.06 dB |

`recent` falls under the code's floor (1e-9, `:409`) about 400 ms after the peak (375 ms in the model), and the weight drops from 1 to 0 in one sample. The fast path has long since recovered, so the gain rises 3.8 dB in 1 ms. That's after every isolated peak on a quiet passage: a drum break, a final hit, a podcast plosive. A candidate fix judges the weight only while the reduction is there and not falling (`depth >= recent`) and keeps it during the release. In the model it removes the jump (largest rise in 1 ms 0.22 dB), brings the gain back within 1 dB after 181 ms (376 ms today), and keeps the dense mix within 0.1 dB of today's loudness (steady bass THD moves from −60 to −55 dB, which S3 then removes). Its last 0.1 dB recovers slowly (about 1 s), and it interacts with S3 (the drum loop moves 5 dB with both on), so the design note must model the pair together, along with a crest-factor alternative (S2).

**Hold (should change, S3).** The short sliding minimum spans the Lookahead window only (`:387`), 2 ms at the defaults. The release then starts within each bass half-cycle (9 ms at 55 Hz). From the model, at 10 dB of reduction on a steady sine:

| THD | 40 Hz | 55 Hz | 100 Hz |
|---|---|---|---|
| Defaults (Auto on) | −59.9 dB | −64.1 dB | −71.6 dB |
| Auto off | −26.2 dB | −29.6 dB | −39.4 dB |
| Hold 12 ms (Auto on or off) | −147.9 dB | −107.7 dB | −166.4 dB |

Under a kick every 500 ms, the bass's ripple products 250-450 ms after each kick are −57.8 dB at the defaults and −36.8 dB with Auto off, against −90.9 and −118.8 dB with the hold. The loudness cost at the same ceiling: −0.04 dB on the dense test mix and −0.21 dB on drums and bass with Auto on, −0.56 and −0.32 dB with Auto off. Signalsmith's limiter separates attack (the lookahead), hold and release in just this way [4]. The hold delays the release by 12 ms; CI's existing test (40 Hz, 10 dB of reduction, Auto release, `docs/measurements/limit.txt`) would stay well inside its 1 %.

## 3. The leaders' sound

Round 1's leaders (`../limit.md` §4), plus three praised mainly for their sound. "Ours" judges sound, not features.

| Plugin | What people hear | How it's made | Ours |
|---|---|---|---|
| FabFilter Pro-L 2 | transparent to aggressive by style; Safe for classical, Modern as "the new standard for all-purpose, transparent limiting" | documented: eight program-dependent styles, separate Lookahead, Attack and Release, channel linking for transients and release separately [1]. Inferred: each style is a set of hold, release and weighting rules | **worse** at the defaults until S1; fewer styles (S5); no separate attack (LIMIT-9) |
| iZotope Ozone Maximizer | IRC modes; transient emphasis keeps punch | round 1 [4], [10], [20] | worse on transients (LIMIT-9) and multiband (LIMIT-10) |
| Waves L2 | "not thought to be the most transparent", but works for many genres | ARC auto release, IDR dither [8] | equal in idea; ARC is described as fast after transients, ours isn't (S1) |
| Logic Adaptive, Ableton Limiter | stock, clean | round 1 | equal |
| LoudMax, Limiter No6 | free standards | round 1 | equal; No6's slow RMS stage is Soul Comp's job |
| **Weiss MM-1** (Softube) (sound) | "clean, lovely, and smooth"; a forum user likes it "better than the Waves L2" | the Weiss DS1-MK3's dynamics (peak and RMS together, the crest choosing the release, release delay) behind one knob [2], [9], [10] | **worse**: our Auto release has neither the crest choice (S2) nor a release delay (S3) |
| **Newfangled Elevate** (sound) | "a significant increase in loudness … with little subjective change to the tonality", "minimal artifacts" | 26 bands on a perceptual (MEL-scale) filter bank; Adaptive Gain limits how far bands' reductions differ; Adaptive Speed sets times per band; transient emphasis per band; a final clipper with a soft-to-hard Shape [7] | **missing**: coupled bands (LIMIT-10), transient emphasis (LIMIT-9), clipper shape (S6) |
| **Leapwing LimitOne** (sound) | praised on acoustic music, articulate guitar, bowed strings and hi-hats | a hybrid of frequency-domain and time-domain processing, two stages, clipping [11], [12] | **missing**: no spectral stage; LIMIT-10 is the cheap step towards it |

## 4. Sound mistakes

Only those round 1 didn't list.

| Mistake | Why it matters | Ours | Source |
|---|---|---|---|
| A sustained-or-transient weight read from two decaying averages after the reduction has ended | the slow path is chosen after short peaks, the opposite of the intent | **MISTAKE** `TruePeakLimiter.h:404-409` | model |
| A hard floor that switches a blend weight from 1 to 0 in one sample | a 3.8 dB gain step in 1 ms, 375 ms after an isolated peak | **MISTAKE** `TruePeakLimiter.h:409` | model |
| A hold no longer than the lookahead | the release rides the bass waveform: 5 % THD at 40 Hz with Auto off | **MISTAKE** `TruePeakLimiter.h:387` | [4], model |
| A manual that describes the intended behaviour, not the built one | users expect fast recovery after peaks | `docs/limit-manual.md:11` | model |

## 5. Proposed items

All are new-instance changes through Limit's next DSP revision (revision 2; P6-CORE-1), unless they add a parameter. Each goes through section 5 of `docs/phase6.md` (A/B, then blind ABX). Only Limit uses the limiter's Auto release (Comp and MultiComp use `Compression.h`), so S1 to S3 touch Limit and its band limiters only.

**P6-LIMIT-S1. Auto release: judge the peak while it's there, and no jump.** Better for everyone. Priority: high. Effort: M (a model of the options first, with S3). CPU: none (a compare per sample). No parameter. The weight is set while the reduction is present and not falling, held through the release, and never switched by a floor. The design note compares the latched weight against a crest-factor weight (S2), and the slow 0.1 dB tail. A/B: a drum break and a podcast voice with plosives, 4-8 dB of reduction, at the defaults otherwise, today against the fix; and a dense master, which must not change by more than 0.2 dB of loudness. Test: one 2 ms peak 10 dB over on a quiet pad, no gain rise faster than 0.5 dB per ms; within 1 dB after 200 ms (376 ms today); the 40 Hz CI test unchanged within its limit. The manual's Auto release sentence is then true.

**P6-LIMIT-S2. Auto release: transients by crest factor, not by how often they come.** Better for everyone if the A/B agrees, otherwise taste. Priority: medium. Effort: M. CPU: one one-pole per channel, under 2 % of Limit. As Weiss: when the peak stands well above the RMS, the fast path applies whatever the rhythm, so a drum pattern isn't treated as sustained. Today a drum and bass loop comes out 8.0 dB quieter with Auto on than off at the same ceiling, and 7.6 dB quieter with S1's candidate. A/B: a drum loop, a full mix and a solo piano, 4-8 dB of reduction, S1 alone against S1 with S2, level-matched.

**P6-LIMIT-S3. A 12 ms hold before the release.** Better for everyone. Priority: high. Effort: S. CPU: none (the sliding minimum spans window + hold; its ring grows by 576 samples at 48 kHz, 2304 at 4x). No parameter. Applies to the final stage and the band limiters, both release modes. Shares the reasoning with COMP-S2 and MULTICOMP-S1. A/B: a bass-heavy master and a kick and 808 loop at 6-10 dB of reduction, Auto on and off. Test: 40, 55 and 100 Hz at 10 dB of reduction, THD under −100 dB, Auto on and off (−26 to −72 dB today); loudness on the dense test mix within 0.1 dB of today's with Auto on.

**P6-LIMIT-S4. Transients and coupled bands raised (LIMIT-9, LIMIT-10).** Taste. Priority: medium (from low). No new work here: the sound view raises both items, since the limiters praised for their sound (Pro-L 2 Dynamic, Ozone, Elevate) all preserve transients or couple bands. LIMIT-10 should follow Elevate's documented Adaptive Gain: a limit on how far the bands' reductions may differ. A/B as in round 1.

**P6-LIMIT-S5. A Safe style.** Taste. Priority: low. Effort: S after S3. Needs approval (a fourth Style choice, appended). CPU: none. A longer hold (about 25 ms) and a release that never goes under 200 ms, for acoustic and classical material, as Pro-L 2's Safe ("no distortion ever") [1]. A/B: solo piano and a string quartet at 3-4 dB of reduction, Clean against Safe.

**P6-LIMIT-S6. Clipper shape.** Taste. Priority: low. Effort: S. Needs a parameter (approval), default today's knee. CPU: none. From the soft knee to a hard clip, as Elevate's Shape [7]. A/B: a drum bus, Clip 3 dB, soft against hard.

**Changes to round 1's items from the sound view.**
- LIMIT-9 (attack separate from lookahead) and LIMIT-10 (coupled multiband) rise to medium (S4).
- LIMIT-8 (weighted noise shaping) stays low: it matters only at 16 bits.
- LIMIT-1, 4 and 7 (built, revision 1) are unchanged.

## 7. The user's review (8 December 2026)

All six approved: S1 (Auto release judged during the peak, no jump), S2 (crest-factor transients, the default if the A/B agrees), S3 (12 ms hold), S4 (LIMIT-9 and LIMIT-10 raised to medium), S5 (a Safe style) and S6 (Clipper shape). Each gets its design note first; the sound changes go through section 5's A/B and ABX.

## 6. Sources

1. FabFilter, Pro-L 2 manual (styles; Lookahead, Attack, Release; channel linking for transients and release): https://www.fabfilter.com/downloads/pdf/help/ffprol2-manual.pdf ; help, advanced settings: https://www.fabfilter.com/help/pro-l/using/advancedsettings
2. Softube, Weiss DS1-MK3 manual (release chosen by peak against RMS; release delay), as in `comp.md` [3]: https://www.softube.com/us/user-manuals/weiss-ds1-mk3
3. Waves, Linear-Phase MultiBand user guide (ARC: release set "according to the actual attenuation", the trade between distortion and pumping): https://manuals.plus/waves/linmb-linear-phase-multiband-software-audio-processor-manual
4. G. Luff (Signalsmith Audio), "Designing a straightforward limiter" (attack, hold and release separate; example 5 ms attack, 15 ms hold, 40 ms release): https://signalsmith-audio.co.uk/writing/2022/limiter/
5. Waves LinMB guide, Opto behaviour ("putting on the brakes" near 0 dB of reduction), as [3].
6. Production Expert, "FabFilter Pro-L 2 Styles For Music Mastering Explained": https://www.production-expert.com/production-expert-1/fabfilter-pro-l-2-for-music-mastering-in-2026-which-style-and-why-it-matters
7. Sound On Sound, Newfangled Audio Elevate review (MEL-scale filter bank, 26 bands; Adaptive Gain and Speed; transient emphasis; clipper Shape): https://www.soundonsound.com/reviews/newfangled-audio-elevate
8. Sage Audio, "Top 7 Mastering Limiter Plugins" (L2 "not thought to be the most transparent"): https://www.sageaudio.com/articles/top-7-mastering-limiter-plugins
9. Sounds of Revolution, Weiss Complete Collection review (MM-1 "clean, lovely, and smooth"): https://www.sounds-of-revolution.com/review-weiss-complete-collection/
10. Sound On Sound forum, Weiss DS1-MK3 and MM-1 (preferred to the L2): https://www.soundonsound.com/forum/viewtopic.php?t=60787
11. Gearspace, Leapwing's announcement of LimitOne (a hybrid of frequency-domain and time-domain processing): https://gearspace.com/threads/leapwing-presents-limitone-a-spectral-approach-to-limiting-and-clipping.1435458/
12. A mastering engineer's LimitOne notes (acoustic music, transients), as quoted in the search result: https://www.facebook.com/steve.quadra/posts/leapwing-limitone-notesi-dont-review-a-lot-of-plugins-really-and-only-if-i-find-/2920742031418778/
