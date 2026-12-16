# Phase 6 design note: Soul Comp

**Status: approved (user, 8 December 2026): every recommendation, the layouts and the proposed drops** (`README.md`). No code before it's approved.

This note covers everything approved for Comp that still needs a design:

| Item | What | Kind | How it reaches you |
|---|---|---|---|
| COMP-S1 | Feedback reaches the ratio shown | sound fix | revision 2 |
| COMP-S2 | Auto release holds through bass ripple | sound fix | revision 2 |
| COMP-S3 | Hold 10 ms as the new-instance default | default | new instances |
| COMP-S4 | Crest-chosen release in Auto | sound fix | revision 2 |
| COMP-S5 | "Follow GR": Character's drive follows the reduction | parameter | appended, default 0 |
| COMP-S6 | Four factory presets | presets | after S1 and S2 |
| COMP-7 | Hilbert detector (round 1, step 6) | parameter | proposed dropped (D6) |
| COMP-9 | Peak/RMS blend (round 1, step 6) | parameter | proposed dropped (D6) |

The reviews: `research/phase6/sound/comp.md` and `research/phase6/comp.md`. Model: `comp-model.py`, beside this note (`python comp-model.py`; part 2 takes a few minutes). Mockup: `reference/phase6/79__comp_p6_follow_mockup.png`, drawn by `design/phase6-mockup-src/comp_follow_mockup.py`.

Comp is at DSP revision 1 (COMP-5, CORE-8, CORE-6). S1, S2 and S4 make **revision 2**. Revisions 0 and 1 keep their code, and their legacy render tests prove it. COMP-6 (detector EQ at the base rate when oversampling, step 5) is unaffected and keeps its own approval.

`Compression.h` is shared with MultiComp, so every change there is a new option that defaults off. MultiComp's own items (its S1 hold per band, and its S4 feedback ratio, which reuses S1) come in its note and choose these options there.

## 1. COMP-S1: feedback reaches the ratio shown

**The fault.** In feedback mode the detector reads the output, and the gain computer applies slope S = 1 − 1/R to it. The loop settles at a static ratio of 1 + S = 2 − 1/R: 4:1 gives 1.75:1, and ∞:1 gives 2:1.

**The obvious fix, and why not.** The review proposed a loop slope of R − 1, which settles exactly at R:1. The model (part 1) shows it makes the loop ring. The loop's two poles (the follower's attack and the RMS detector) move apart in gain without moving apart in time. At the defaults (Attack 3 ms, RMS 5 ms), the reduction overshoots a step by:

| Ratio | Today | Loop slope R − 1 |
|---|---|---|
| 2:1 | 0.7 % | 3.5 % |
| 4:1 | 2.0 % | 15 % |
| 10:1 | 2.9 % | 34 % |
| 30:1 | 3.3 % | 55 % |

Slowing the attack by the change in loop speed doesn't cure it (overshoot still 16 to 36 % at the defaults). Capping the attack can't either, because the overshoot isn't monotonic in the attack. The loop simply can't carry that gain with a detector that lags.

**The design: today's loop, plus a feed-forward term.** The reduction target becomes

    target = reduction (output level, slope S) + reduction (input level, slope S²),   S = 1 − 1/R

Above the knee, the static reduction is then (S + S²) / (1 + S) of the input's excess, which is exactly S, the reduction a feed-forward compressor at R:1 gives. So:
- **The static ratio is the one shown.** The model (part 2, a 1 kHz sine 30 dB over) gives 1.50, 4.02 and 10.15 at 1.5, 4 and 10:1 at the defaults: the same as feed-forward mode, to two decimals, at 1x, 2x, 4x and 8x. At RMS 0.1 ms both modes read high (5.05 at 4:1), because the follower catches the sine's peaks. That's the detector, not the loop.
- **The loop is today's**, so its timing and its overshoot are today's to the sample (part 1, column B equals column "today" in every case: every attack, RMS size and ratio). The "gentler, program-dependent" feel of feedback is kept. At high ratios, half the reduction now comes from the input, so feedback mode sounds less different from feed-forward as the ratio rises. That's the price of the ratio, and the A/B judges it.
- **No stability check is needed**: the loop gain doesn't change. Ripple on the 1 kHz sine is at most 0.07 dB at RMS 0 at every oversampling factor.

**Details.**
- The input term reads the same detector input as the loop would without feedback: the main signal after Character Pre, through a second copy of the detector's cuts, EQ and RMS. Only in feedback mode with a main detector input (feedback is already ignored for sidechain inputs). Feed-forward mode doesn't run the copy.
- The knee applies to each term with its own slope, so within the knee the curve is a blend of the two. The graph (`CompGraphs.cpp:530`) draws the static input-to-output curve the loop reaches, computed by solving it per point when Feedback is on. Above the knee that's the shown ratio.
- Range caps the sum. Auto make-up's formula is already the feed-forward one, so it's right again without a change.
- **Classic** smooths levels, not the reduction. In feedback, both levels go through the follower (a second follower state), then the two terms are summed. **Optical** takes the summed target, as it takes today's.
- **Upward** has the same fault in feedback (its lift is computed from the output). The same blend applies: the lift is computed from the output at today's slope plus from the input at the slope squared. Max lift and Floor apply to the sum (D1).
- ∞:1 is S = 1, so the input term's slope is 1. That's finite, and no cap is needed.

**Cost.** One more detector path per channel in feedback mode only: the cuts and EQ are already skipped while off (CORE-8 and COMP-3), so at the defaults it's one SVF pair and an RMS one-pole, about +8 % of Comp in feedback mode (an estimate; measured in the push).

**Tests.** The static ratio within 2 % of the knob from 1.5:1 to 20:1, at RMS 5 ms, at 1x to 8x; feedback against feed-forward on a steady sine: the same static output within 0.1 dB; at Attack 0, RMS 0, every factor: finite and ripple under 0.1 dB; Upward in feedback: the lift within 0.2 dB of feed-forward's at steady state; revision 1 renders unchanged.

## 2. COMP-S2: Auto release holds through bass ripple

With Auto release on (revision 2), both release stages wait at least 16 ms after the last sample at or above the envelope, as Hold makes them wait today. When Hold is set longer, Hold wins. `Ballistics` gets `setAutoReleaseHold (ms, rate)`, 0 by default, so MultiComp and every older revision are unchanged.

Model (part 3a), a sine 12 dB over threshold, Attack 3 ms, Release 200 ms, RMS 5 ms:

| | 40 Hz | 50 Hz | 100 Hz |
|---|---|---|---|
| Plain release | −52.9 dB | −56.7 dB | −68.7 dB |
| Auto today | −40.9 dB | −44.6 dB | −56.3 dB |
| Auto + S2 | −141.8 dB | −144.9 dB | −156.6 dB |

A hit's release starts 16 ms later. On the drum test (part 3b), the reduction comes back within 0.5 dB in 186 ms instead of 216 ms: the hold delays the start, but the slow stage hasn't been dragged down by the ripple meanwhile.

**Tests.** 40, 50 and 100 Hz, 12 dB over, Auto: THD under −80 dB; Hold 30 ms with Auto: the hold is 30 ms, not 46; MultiComp's renders unchanged.

## 3. COMP-S3: Hold 10 ms as the new-instance default

The Hold parameter's default goes from 0 to 10 ms. Nothing else changes.

- **Old projects keep 0.** States saved before Hold existed (before v1.7.0) don't mention it, and a missing parameter takes its default (`FancyProcessor.cpp:166`). Comp overrides `valueForMissingParameter` so a missing `hold` reads 0, as Delay already does for its own case. Every state since v1.7.0 stores Hold, so they load as saved.
- **Factory presets.** They're written as differences from the defaults (`CompProcessor.cpp:236`), so every factory preset gets Hold 10 ms (D2).
- With Auto release on, S2's 16 ms is the larger and applies.
- Model (part 3a): Hold 10 ms takes the defaults' 50 Hz THD from −56.7 to −144.9 dB, and 40 Hz to −83.1 dB. Every release starts 10 ms later.

**Tests.** A new instance reads 10 ms; a v1.6 state without `hold` reads 0 and renders as before; the host harness's default-value test updated.

## 4. COMP-S4: a crest-chosen release in Auto

**What.** Auto release keeps its two stages (a fast stage down to a slow floor), but the fast stage's time now depends on what caused the reduction. After a transient it's Release / 10, as today. After a sustained level it's Release, so steady material releases slowly and doesn't pump. This is Weiss's and Kotelnikov's behaviour (the leaders known for transparent bus compression).

**How**, per channel, in revision 2 with Auto release on:
- crest = the detector's level (its own RMS size) − a 300 ms RMS of the same filtered detector signal, in dB;
- w = clamp ((crest − 1 dB) / 4 dB, 0, 1): 0 for steady material, 1 for a hit 5 dB or more above the recent average;
- w is held at its peak and decays at Release's rate, so the release after a hit is judged by the hit;
- the fast stage's time is Release × 10^(−w), interpolated in log time (Release / 10 at w = 1).

The weights were tuned in the model (part 3). The review's first guess (3 dB to 9 dB) made hits release slower than today's Auto.

| Part 3 | Plain release | Auto today | Auto + S2 | Auto + S2 + S4 |
|---|---|---|---|---|
| a. 50 Hz THD | −56.7 dB | −44.6 dB | −144.9 dB | −144.9 dB |
| b. drum hits over a pad: back within 0.5 dB | 293 ms | 216 ms | 186 ms | 204 ms |
| c. a sustained 10 dB drop: settled within 0.5 dB | 459 ms | 515 ms | 465 ms | 738 ms |
| c. pumping on steady noise (reduction's spread) | 0.06 dB | 0.09 dB | 0.12 dB | 0.06 dB |

So hits release as fast as today's Auto. Steady material pumps half as much and follows a sustained change at Release's own pace, which is the point. The A/B is a mix bus at 2-4 dB of reduction, 2:1, Auto release, against today's Auto.

**Cost.** One one-pole and a `log10` per channel per sample while Auto is on (the 300 ms mean square; the short level is the detector's own): about 4 % of Comp at the defaults with Auto on, nothing with it off. The `log10` can be avoided by comparing mean squares with a cached factor, as in CORE-10, which makes it bit-exact to the dB form (to measure).

**Tests.** The three model cases in C++ within 10 % of the model's times; Auto off: unchanged; revision 1: unchanged.

## 5. COMP-S5: "Follow GR"

**Parameter.** `charFollow`, "Follow GR", 0 to 100 %, default 0, appended after the last parameter. A state without it reads 0, the sound it was saved with.

**DSP.** Character's drive becomes Drive + Follow × reduction (dB), per channel, using that channel's reduction after its follower (already smoothed), capped at 36 dB. At Follow 100 %, each dB of reduction adds a dB of drive, so the harmonics grow only where Comp squeezes, as in a Distressor or a hard-pushed 1176. In Position Pre, the reduction used is the previous sample's (the detector runs after Pre), a one-sample lag nobody can hear. Character's added part is already divided by the drive gain, so the level stays matched as the drive moves; only the harmonics change.

**Cost.** One `exp` per channel per sample while Follow is above 0 and the reduction is above 0. Nothing while Follow is 0 or Character is off. Estimated under 10 % of Comp.

**Layout.** One medium knob in the EDIT drawer's Character tab, right of Drive, at drawer (140, 146, 90, 123): the same style and size as Drive, with "Follow GR" above and its value below. The space is empty today, so nothing moves and the window doesn't grow. See mockup 79. It's greyed while Type is Off, as Drive is. The tab's note gains one line: "Follow GR: drive rises with the gain reduction."

**Tests.** Follow 0: bit-identical to the same revision without it; a lead vocal at 4:1 and 8-10 dB of reduction, Warm Post 6 dB: H2 rises with the reduction (the curve's analysis at three levels); the added part's level at the fundamental within 0.1 dB of Follow 0's.

## 6. COMP-S6: four factory presets

After S1 and S2 are in. The names describe behaviour, not hardware:

| Preset | Category | Settings (others at the defaults) |
|---|---|---|
| Clean Bus | Bus | Auto release, 2:1, Highpass 90 Hz, Attack 10 ms, Release 200 ms, Threshold −18 dB |
| Feedback Glue | Bus | Feedback, 3:1, Knee 12 dB, Attack 10 ms, Release 300 ms, Threshold −20 dB |
| Opto Vocal | Vocals | Optical, 3:1, Attack 10 ms, Release 300 ms, Threshold −22 dB |
| Grit Vocal | Vocals | 8:1, Attack 0.5 ms, Release 60 ms, Character Bright Post 6 dB, Follow GR 100 %, Threshold −24 dB |

You listen in REAPER; no A/B is needed. They join the preset browser's categories and the manual's preset table.

## 7. COMP-7 and COMP-9

- **COMP-7** (Hilbert detector) aimed at the bass ripple that S2 and S3 remove for no CPU. Proposed: dropped (D6).
- **COMP-9** (peak/RMS blend) was S4's parameter form. S4 already gives the program-dependent release, and MultiComp's S6 adds Crest per band. Proposed: dropped for Comp (D6). Its detector code would be MultiComp S6's if you later want it here.

## 8. Decisions for you

- **D1.** Upward gets S1's correction in feedback too (recommended), so both directions reach their ratios.
- **D2.** Factory presets take S3's Hold 10 ms (recommended: they're new instances). The alternative pins `hold = 0` in each.
- **D3.** S4's weights as tuned (crest 1 to 5 dB). The A/B can move them before release.
- **D4.** S1 as option B, today's loop plus the feed-forward term (recommended). The alternatives: (A) loop slope R − 1, which rings (15 to 55 % overshoot at the defaults); (C) no sound change, with the graph and the manual showing the real 2 − 1/R ratio.
- **D5.** Follow GR's cap at 36 dB of total drive (Drive's own maximum is 24).
- **D6.** COMP-7 and COMP-9 dropped.

## 9. Order of work and release

One push for revision 2 (S1, S2, S4) with S3's default, S5's parameter and its knob. Then the A/B on your clips (S1: a drum bus and a vocal at 4:1 and 10:1 in feedback; S2 and S3: bass and a kick; S4: a mix bus). Then S6's presets once their sounds are settled. The manual's Character and Options sections, the checklist and the preset table are updated in the same push.

## As built (10 December 2026, branch `p6-comp-rev2`)

One push, as section 9 says: revision 2 (S1, S2, S4), S3's default, S5's parameter and knob, the manual, checklist and A/B file (`docs/research/phase6/ab/comp-round2.json`, `"old": 1`). S6's presets follow the A/B. Code: `plugins/comp/src/CompDsp.*`, `CompProcessor.*`, `CompEditor.*`, `CompGraphs.*`; `Ballistics::setAutoReleaseHold` in `fancy-core/include/fancy/dsp/Compression.h`. Tests: `tests/CompRound2Tests.cpp`.

- **S1.** Each channel has an `InputPath` (detector, EQ states, extra cut sections, and a follower for Classic), filtered by the same functions as the main path (now templates). It runs only in revision 2 with feedback from Main L+R, L, R, Mid or Side, and starts from rest when it comes on. The graph (EDIT > Upward) solves out + R (out, S) = in - R (in, S²) per point by bisection when that applies.
- **S1's tests, checked against the model first:** the knob's ratio within 2 % from 1.5:1 to 10:1 (model: +0.08 % to +1.5 %); feedback against feed-forward within 0.05 dB from 1.5:1 to 20:1 at 1x to 8x (model: 0.0006 dB). Not "within 2 % to 20:1": at 20:1 the model reads 20.64 for feedback and feed-forward alike, the RMS detector's ripple on the sine, not the loop.
- **S4.** The held weight decays towards 0, `w_held = max (w, w_held (1 - release))`, as the model does (a first draft decayed towards w). The fast coefficient is worked out again only when w moves by more than 0.001. The tests' margins come from the model over three noise seeds: a hit's release 0.93 to 0.95 x today's Auto (test 0.80 to 1.05), settling 1.45 to 1.51 x (test > 1.25), pumping 0.61 to 0.83 x (test < 0.92).
- **S5.** The test checks that H2 grows with the reduction; the fundamental's shift is printed against a loose 1.5 dB bound, since Character's soft curve loses a little fundamental as the drive rises (an estimate of 0.3 to 0.7 dB at 8 dB of reduction with Warm's low tilt, where section 5 expected 0.1 dB). The run's figure goes here.
- **CPU:** `comp round2 cpu measurement` (revision 1 against 2 at the defaults, in feedback and with Auto; Follow GR 0 against 100 %). Figures to come from the run.
- **Round 2 ABX** (user, 12 December 2026; logs in `renders-round2/abx/<nn>/results.txt`, stopping at 12 right or 5 wrong): S1 7/12, S2 2/7, S4 5/10. None heard, so all three ship in revision 2. (S1's first try, 0/5, was set aside: the user heard a level change but compared at different points of the clip.)
- **S6** (16 December 2026, user; branch `p6-comp-presets-dynamic-default`): the four presets in `createPresets()` with section 6's values, every other setting at its default (so Hold 10 ms, D2). Test: `tests/CompRound2Tests.cpp`. **Auto make-up is on in all four** (user, 16 December 2026), which section 6's table doesn't list. Rendered with the round 2 build on the user's nine clips, the level against the input, without and with it: Clean Bus −2.7 to −0.4 LU, now +1.8 to +4.1; Feedback Glue −6.8 to −2.4, now −0.1 to +4.3; Opto Vocal −8.2 to −2.5, now −0.8 to +4.8; Grit Vocal −12.2 to −4.5, now −6.1 to +5.3. Peaks of the first three can pass 0 dBFS on loud clips (+4.2 dBFS at most), with Limit output off. Switching to one while playing swells: make-up and Threshold glide together over 20 ms, and until Threshold is under the signal nothing holds the gain down. Modelled on a -12 dBFS sine from the defaults: Grit Vocal +6.4 dB over A's level for about 25 ms, smooth, no click (the model gives the A/B test's CI figures to 0.1 %). Parallel Crush has always done the same (+6.9 dB). The A/B test (`WorkflowTests.cpp`) now scales its step limit by that level.
