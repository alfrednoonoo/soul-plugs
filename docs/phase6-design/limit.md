# Phase 6 design note: Soul Limit

**Status: approved (user, 8 December 2026): every recommendation, the layouts and the proposed drops** (`README.md`). No code before it's approved.

This note covers everything approved for Limit that still needs a design:

| Item | What | Kind | How it reaches you |
|---|---|---|---|
| LIMIT-S1 | Auto release judged during the peak, with no jump | sound fix | revision 2 |
| LIMIT-S2 | Auto release: transients by crest factor | sound fix | revision 2, if the A/B agrees |
| LIMIT-S3 | A 12 ms hold before the release | sound fix | revision 2 |
| LIMIT-S5 | A Safe style | parameter (a fourth choice), layout | appended |
| LIMIT-S6 | Clipper shape | parameter, layout | appended, default today's knee |
| LIMIT-10 (S4) | Coupled bands (round 1, step 6; raised to medium) | parameter, layout | appended, default off |
| LIMIT-9 (S4) | Attack separate from Lookahead (round 1, step 6; raised to medium) | parameter | proposed dropped: Lookahead already is it (D6) |
| LIMIT-8 | Weighted noise shaping (round 1, step 6) | dither curve | proposed dropped (D7) |

The reviews: `research/phase6/sound/limit.md` and `research/phase6/limit.md`. Model: `limit-model.py`, beside this note; it reuses round 2's port of the limiter. Mockups: `reference/phase6/89__limit_p6_safe_coupled_mockup.png` (main page) and `90__limit_p6_clip_shape_mockup.png` (EDIT drawer), drawn by `design/phase6-mockup-src/limit_safe_mockup.py`.

Limit is at DSP revision 1 (v1.7.5: LIMIT-1, 4, 7, CORE-6). S1 and S3, and S2 if its A/B agrees, make **revision 2**. Revisions 0 and 1 keep their code, and their legacy render tests prove it. Only Limit uses `TruePeakLimiter`'s Auto release (Comp and MultiComp use `Compression.h`). Each change applies to the final stage and to the band limiters, which share the pipeline.

## 1. Auto release: S1, S2 and S3 (revision 2)

**Today** (`TruePeakLimiter.h:394-410`), the slow path is blended in by `weight = clamp (sustained / recent)`, where sustained and recent are 300 ms and 20 ms averages of the reduction depth. After a short peak both averages decay, and recent decays faster, so the ratio passes 1 and the release goes slow. Then, about 375 ms later, recent falls under the code's 1e-9 floor and the weight drops from 1 to 0 in one sample: a 3.8 dB jump in a millisecond.

**S1.** The weight is worked out only while the reduction is there and not falling (`depth > 0` and `depth ≥ recent`), and kept through the release. There's no floor.

**S2.** The judgement comes from the input's crest factor instead of how often the reduction comes, as Weiss's does:
- crest = the input's peak envelope (instant up, 300 ms down) over its 300 ms RMS, in dB, linked as the gain is;
- weight = clamp ((14 − crest) / 8, 0, 1): 6 dB or less is sustained and gets the slow release, 14 dB or more is a transient and gets the fast one.

It's judged and kept as in S1. Cost: two one-poles per channel, under 2 % of Limit.

**S3.** The short sliding minimum spans the window plus 12 ms, so the gain holds 12 ms before any release, in every release mode and curve. The latency doesn't change. The minimum's ring grows by 576 samples at 48 kHz (2304 at 4x).

Model (part 1), Clean, Lookahead 2 ms, Release 80 ms:

| | After a 2 ms burst 10 dB over: back within 1 dB | Largest rise in 1 ms | Drums and bass, against Auto off | Dense mix, against today | 55 Hz THD at 10 dB of reduction |
|---|---|---|---|---|---|
| Today | 376 ms | 3.78 dB | −7.97 dB | 0 | −71.2 dB |
| Auto off | 151 ms | 0.23 dB | 0 | +1.96 dB | −29.6 dB |
| S1 | 181 ms | 0.22 dB | −7.61 dB | +0.02 dB | −65.8 dB |
| **S1 + S3** | 204 ms | 0.21 dB | −2.98 dB | +0.09 dB | −149.0 dB |
| **S1 + S2 + S3** | 163 ms | 0.23 dB | −0.32 dB | +0.74 dB | −149.8 dB |
| Auto off + S3 | 163 ms | 0.23 dB | −0.32 dB | +1.40 dB | −126.6 dB |

- **S1 removes the jump** and brings the release back after a lone peak in 181 ms instead of 376. The dense mix moves 0.02 dB, inside round 2's 0.2 dB limit.
- **S3 removes the bass ripple** (THD −149 dB with Auto on, −127 with it off). The hold also stops the fast path from riding the drum loop, which comes back 4.6 dB louder.
- **S2** makes the drum loop as loud as Auto off (−0.32 dB), but it also lifts the dense mix by 0.74 dB. The mix's crest sits around 10 dB, so the weight puts it half on the fast path, more than round 2's 0.2 dB rule for S1 allows. So S2 goes in only if its A/B prefers it, level-matched, on the drum loop, the full mix and a solo piano. The numbers 14 and 8 are the A/B's to move (D2).

**Tests.** One 2 ms peak 10 dB over a quiet pad: no gain rise over 0.5 dB in 1 ms, and within 1 dB after 220 ms; 40, 55 and 100 Hz at 10 dB of reduction: THD under −100 dB with Auto on and off; the dense mix within 0.2 dB of today's loudness with S1 and S3; the 40 Hz CI test within its limit; revisions 0 and 1 unchanged. The manual's sentence that Auto release "speeds it up for short peaks" is then true.

## 2. LIMIT-S5: a Safe style

**Parameter.** Style gets a fourth choice, Safe, appended after Clean, Punchy and Dense. Old projects can't have chosen it, so it needs no revision and behaves the same in any.

**DSP.** Clean's smoothing, a 25 ms hold, and the release never under 200 ms (the Release knob still works above that). With Auto release on it uses S2's crest weight whatever revision 2 settles. It's for acoustic and classical material, as Pro-L 2's Safe ("no distortion ever"). Model: 55 Hz THD −149.8 dB; a lone peak takes 398 ms to come back within 1 dB, as intended; the dense mix is 0.39 dB louder than today's Clean.

**Layout (mockup 89).** The Style switch grows from 172 to 228 px wide, from (52, rowY + 1) as today, with Safe as its fourth segment. Auto to target stays at x 290, 11 px clear.

**A/B.** Solo piano and a string quartet at 3-4 dB of reduction, Clean against Safe.

**Tests.** Safe's release never faster than 200 ms; THD under −100 dB at 40 Hz and 10 dB of reduction.

## 3. LIMIT-S6: the clipper's shape

**Parameter.** `clipShape` ("Clip shape"), 0 to 100 %, default 0, appended. 0 is today's knee, bit for bit.

**DSP.** `softClip` (`LimitDsp.cpp:668`) starts its quadratic knee 6 dB under the ceiling. With Shape s the knee starts at −6 × (1 − s) dB, so 100 % is a hard clip at the ceiling. It runs where the clipper runs today, at the oversampled rate. Model (part 2), a sine 3 dB over the clip: THD −19.3, −18.3 and −17.5 dB at 0, 50 and 100 %. The difference grows on lighter overs, where the soft knee touches more of the wave than the hard clip does.

**Layout (mockup 90).** A "Shape" knob under Clip in the EDIT drawer, at drawer (556, 364, 76, 92), Clip's size. Tooltip: "The clipper's knee: soft rounds the peaks from 6 dB under the clip level, hard cuts them flat at it. Use oversampling with hard."

**A/B.** A drum bus, Clip 3 dB, Shape 0 against 100 %.

**Tests.** 0 bit-identical; at 100 % no output above the clip level; the curve continuous at every Shape.

## 4. LIMIT-10: coupled bands

**Today** each band is limited 3 dB under the ceiling on its own (`LimitDsp.cpp:590-633`), then the full band. A band can be cut where the sum wouldn't have peaked.

**Parameter.** `coupled` ("Coupled"), a toggle, default off, appended. Off is today's sound, bit for bit. With one band it does nothing and is greyed.

**DSP.** At each base-rate sample, before the band limiters:
1. take each band's magnitude |x_b| (linked across channels, as the gain is);
2. work out the full band's required gain G = min (1, ceiling / |Σ x_b|);
3. let the bands keep a total magnitude of G × Σ |x_b|;
4. find the level T where Σ min (|x_b|, T) equals that ("water-filling": the biggest band is cut first);
5. give each band the required gain min (1, T / |x_b|).

Each band's own limiter pipeline (lookahead minimum, hold, release) takes that as its required gain, and the full-band stage after it is unchanged and catches anything left. With the bands aware of the sum, the band stage works to the ceiling itself instead of 3 dB under. Cost: at most four values sorted per sample, negligible.

Model (part 3), a kick in band 1 and a pad in band 2, 6 dB over the ceiling together:

| | Pad band's mean reduction | Between kicks | Kick band's | Output peak |
|---|---|---|---|---|
| Today | 1.50 dB | 1.12 dB | 0.91 dB | 0.00 dB |
| Coupled | 0.83 dB | 0.12 dB (the release tail) | 0.83 dB | 0.00 dB |

**Layout (mockup 89).** A "Coupled" checkbox in the BANDS header, at panel (192, 7, 84, 20) between the band count and Crossover. Tooltip: "The bands share the reduction the whole signal needs, cutting the loudest band first, instead of each limiting on its own."

**Default.** Off. If the A/B prefers Coupled, it becomes the default for new instances, and `stateVersion`'s migration writes off into older states (D4).

**A/B.** A kick and pad loop and a full master with 3 bands, 6 dB of reduction, independent against coupled.

**Tests.** Off bit-identical; the pad band's reduction between kicks at least 0.5 dB under today's in the model's case; no output over the ceiling; 1 band unchanged.

## 5. LIMIT-9 and LIMIT-8

- **LIMIT-9** (Attack separate from Lookahead). Limit's latency is already fixed at the longest lookahead (`LimitDsp.cpp:27-32`), and Lookahead only sets the window, so Lookahead is already the attack: a shorter one ramps later and lets more of a transient's front through, with no latency change. What a separate Attack would add over it is holding the reduction longer than the ramp, and S3's hold now does that. Proposed: dropped (D6).
- **LIMIT-8** (F-weighted noise shaping) changes only the two shaped dither choices and matters only at 16 bits. Round 2 kept it low. Proposed: dropped from Phase 6 (D7).

## 6. Decisions for you

- **D1. S1 and S3 together in revision 2** (recommended).
- **D2. S2 only if its level-matched A/B prefers it;** its 14 and 8 dB are the A/B's to tune. It lifts the dense mix by 0.74 dB.
- **D3. Safe: a 25 ms hold and a 200 ms release floor,** as a fourth Style segment (mockup 89).
- **D4. Coupled bands as a checkbox, default off;** default on later only if the A/B prefers it, with a migration.
- **D5. Clip shape as a knob under Clip** (mockup 90).
- **D6. LIMIT-9 dropped.**
- **D7. LIMIT-8 dropped.**

## 7. Order of work and release

One push: revision 2 (S1, S3, and S2 behind a build switch until its A/B), Safe, Clip shape, Coupled, their controls, tests, manual and checklist. Then the A/Bs on your clips.

## As built (11 December 2026, branch `p6-limit-rev`)

One push, as section 7 says. Code: `fancy-core` `TruePeakLimiter.h` (`holdMs`, `maxHoldMs`, `latchedWeight`, `crestWeight`, and `process`'s external required gain), `plugins/limit/src/LimitDsp.*`, `LimitProcessor.cpp`, `LimitEditor.*`. Tests: `tests/LimitRound2Tests.cpp`. A/B file: `docs/research/phase6/ab/limit-round2.json` (`"old": 1`; Safe, Shape and Coupled are settings, judged in REAPER).

- **S1 and S3** as section 1. Every other user of `TruePeakLimiter` (Comp, MultiComp, Limit's guard and older revisions) leaves the new settings at 0 and off, so it's unchanged to the bit. Tests run the limiter with `LimitDsp::limiterSettings`, the model's own case; the dense mix uses this generator's noise (the model gives +0.04 to +0.10 dB over three seeds).
- **S2** is built (`crestWeight`) and Safe uses it; for the other styles `LimitDsp::crestAutoRelease` stays false until its A/B (D2). To A/B it, flip that constant on a branch.
- **Safe:** the hold allocation is for 25 ms at each limiter's rate (at 8x, 9600 samples a pipeline).
- **Coupled:** magnitudes are max(|L|, |R|) per band and of the sum, at the base rate in the limiter's scale (Ceiling 1). The external required gain goes through a copy of the peak history so it meets its sample. With Coupled on the bands get no 3 dB push.
- **Style automation:** appending Safe moves the normalised positions of the other choices; the manual says so.
- **CPU:** `limit round 2 cpu measurement` (revision 1, revision 2, Safe, 3 bands, 3 bands coupled). Figures to come from the run.
