# Phase 6 design note: Soul TS

**Status: approved (user, 8 December 2026): every recommendation, the layouts and the proposed drops** (`README.md`). No code before it's approved.

This note covers everything approved for TS that still needs a design:

| Item | What | Kind | How it reaches you |
|---|---|---|---|
| TS-S1 | A negative Sustain never lets the tail rise (candidates A and B) | sound fix | revision 2, A or B by the A/B |
| TS-1 | A 25 ms hold on the level envelope (step 5, high) | sound fix | revision 2 |
| TS-6 | Dry in phase with the oversampled Clip (step 5, raised to medium) | sound fix | revision 2 |
| TS-S2 | Attack focus: the attack change only above a frequency | parameter, layout | appended, default Off |
| TS-S3 | A softer Clip curve, shared with LIMIT-S6 | parameter, layout | appended, default today's |
| TS-7 | Two-band mode (round 1, step 6) | parameters, layout | proposed dropped: S2 does it without bands (D6) |

The reviews: `research/phase6/sound/ts.md` and `research/phase6/ts.md`. Model: `ts-model.py`, beside this note; it reuses round 2's port of `gainDbFor`. Mockup: `reference/phase6/92__ts_p6_focus_clip_mockup.png`, drawn by `design/phase6-mockup-src/ts_focus_clip_mockup.py`.

TS is at DSP revision 1 (v1.7.5: TS-5, the off detector filters). S1, TS-1 and TS-6 make **revision 2**. Revisions 0 and 1 keep their code, and their legacy render tests prove it. TS-1 is in this note because S1's numbers depend on it: every figure below for revision 2 has the hold on.

## 1. TS-S1: a negative Sustain (revision 2)

**Today** (`TsDsp.cpp:194-204`) the Sustain amount is the decay's depth (peak memory less the fast follower, over the span) times a window that falls to 0 over Length in Contour's shape. For a positive Sustain the window stops it lifting the noise between hits. For a negative one it lets the cut go while the tail is still sounding, so the tail stalls or swells back.

Both candidates change only a negative Sustain; a positive one renders as revision 1 (with TS-1's hold).

**Candidate A, the cut lets go no faster than the level falls.** The window stays, so Length and Contour keep their meaning. Each sample, the gain may rise by no more than the fast follower fell.

**Candidate B, the cut follows the decay and is held.** No window: the cut is the depth itself, and it only grows (`cut = max (depth, cut)`). So the tail decays at its own rate, Sustain dB lower, as on SPL's design. At the next hit the cut lets go to the depth over 1 ms, under the new attack. Contour then shapes only a positive Sustain.

**Both: a sound coming in without a hit.** Without a rule, a pad fading in after a tom stays cut for seconds in both (model part 1c: still −11.5 dB 650 ms after it starts), since the peak memory falls only 6 dB a second. So each tracks the lowest fast-follower level since the hit, and once the level is 6 dB over that, the cut lets go over Length (A: at |Sustain| per Length; B: the whole cut over Length). In B that's what Length means for a negative Sustain: how quickly the cut lets go of a sound that grows again. The 6 dB is above the fast follower's ripple: on the model's tom and snare room it never fires.

Model (part 1a), the review's tom (110 Hz, 60 dB in 0.8 s), Sustain −12 dB, output relative to the hit, with the largest rise over 20 ms from 30 ms on (the tom alone falls 1.50 dB in 20 ms):

| Length, Contour | | 100 ms | 150 | 200 | 300 | 400 | Largest 20 ms change |
|---|---|---|---|---|---|---|---|
| 60, Medium | revision 1 without the hold (round 2) | −9.2 | −11.2 | −15.0 | −22.5 | −30.0 | **+0.99** |
| | revision 2's hold, today's sustain | −8.7 | −11.2 | −15.0 | −22.5 | −30.0 | +0.14 |
| | A | −8.7 | −11.2 | −15.0 | −22.5 | −30.0 | −0.05 |
| 180, Medium (default) | today's sustain | −12.2 | −16.6 | −17.1 | −22.5 | −30.0 | −0.17 (stalls) |
| | A | −12.2 | −16.7 | −17.1 | −22.5 | −30.0 | +0.06 |
| 180, Smooth | today's sustain | −12.8 | −16.3 | −15.9 | −22.5 | −30.0 | **+0.54** |
| | A | −12.8 | −16.7 | −16.5 | −22.5 | −30.0 | +0.32 |
| 300, Medium | today's sustain | −12.9 | −19.3 | −21.0 | −24.5 | −30.0 | −0.70 |
| | A | −12.9 | −19.3 | −21.0 | −24.5 | −30.0 | −0.69 |
| any Length or Contour | **B** | −13.9 | −23.2 | −27.0 | −34.5 | −42.0 | **−1.50** |

Sharp never swells, so A changes nothing there. What the numbers say:
- **TS-1's hold alone removes most of the swell** (+0.99 to +0.14 dB at Length 60), since the envelope's ripple fed it.
- **A** is a small fix on top: it stops what's left at Medium, but Smooth at 180 ms still rises 0.32 dB, because the fast follower falls in steps and A can't see the tail between them. The tail still stalls, then rejoins the dry decay once Length runs out.
- **B** gives the tail its own decay, 12 dB lower, at every Length and Contour. That's what "shorter sustain" sounds like on SPL's design. It's a bigger change in sound than A.

Model (part 1b), the Room tame preset (Sustain −8, Length 300 ms), a snare with a room tail falling 40 dB in 0.5 s from −12 dB, the tail's level at 100, 200, 300, 400 and 500 ms: today and A −27.0, −32.3, −37.6, −44.0, −52.0 dB; B −28.0, −36.0, −44.0, −52.0, −60.0 dB. With B the room is 8 dB lower all the way down; with A it comes back to the dry room level by 500 ms.

Model (part 1c), a pad fading in over 200 ms after a tom: the gain at 700, 800 and 900 ms is −3.6, 0.0, 0.0 dB today and −10.1, −3.4, 0.0 dB in A and B. The new rule lets it go 100 ms later than today, at Length 180.

**CPU.** None worth measuring: one comparison and one `max` per sample.

**A/B.** As the review set: a tom and a snare with room, Sustain −8 and −12 dB, Length 60, 180 and 300 ms, revision 1 against A and against B; and the Room tame preset on a drum room. ABX picks between A and B (D1).

**Tests.** The model's tom at Length 60 ms, no 20 ms rise over +0.1 dB from 30 ms on (A and B); with B, the tail 12 dB under the dry one from 150 ms; a pad fading in after a hit back to 0 dB within 2 × Length of reaching its level; a positive Sustain renders as revision 2 without S1.

## 2. TS-1: the 25 ms hold (revision 2)

As round 1 designed it: the level envelope holds its peak for 25 ms before its 10 ms release (`TsDsp.cpp:163`). Round 2 asked the note to check that Speed still reads as set. Model (part 4), the attack boost's width at half height on a kick at Attack +12: Speed 2 ms 9.2 ms today, 7.6 with the hold; 8 ms 35.6 against 32.2; 30 ms 109.6 against 109.6. So the boost gets up to a sixth shorter at the fast Speeds and the same at slow ones. Speed still orders the boost as it did, and the manual's description of it stays true; no compensation is proposed.

**Tests.** Round 1's: a 25 Hz sine at Attack +12, Sensitivity 100 %, Dead band 0: THD under −80 dB; the kick tests still pass.

## 3. TS-6: Dry in phase with the oversampled Clip (revision 2)

Measured in round 1 (run 46530982345): with Clip on at 2x, Wet 0 dB and Dry 0 dB sum −10.5 dB short at 18 kHz, because Dry is a plain delay and the wet passes the IIR half-bands. Revision 2 passes Dry through a second oversampler of the same kind (up and straight back down, nothing between), so it has exactly the wet's phase. It runs only while Clip is on, oversampling is on and Dry is above −inf; otherwise Dry is the delay it is today. The latency doesn't change: both oversamplers report the same.

**CPU.** One more up-and-down pair per channel, only in that case. Measured in the build against TS at 2x with Clip on.

**Tests.** Clip on under its knee, Wet and Dry 0 dB, at 2x and 4x: the sum within 0.1 dB of +6.02 dB up to 20 kHz.

## 4. TS-S2: Attack focus

**Parameter.** `attackFocus` ("Attack focus"), Off or 40 Hz to 1 kHz, log, default Off (the knob's bottom end), appended.

**DSP.** The gain splits into the attack part `g_a = 10^(Attack × a / 20)` and the rest `g_r = 10^((Sustain × s − Pump) / 20)`, and the output is

`g_r × (x + (g_a − 1) × HP₁(x))`,

with HP₁ a first-order high-pass at the focus frequency, per channel (or on the Mid or Side path). At `g_a = 1` it's the input exactly, so the low end only moves with Sustain and Pump. It needs no crossover and adds no latency; a first-order filter is required, since a second-order one turns the boost into a cut under the corner through its phase (round 2's model). With focus Off, today's single `pow` and multiply run unchanged, bit for bit. Lookahead and Clip work as they do; the filter runs on the delayed audio.

Model (part 2), four kicks over a 70 Hz bass note, Attack +12 dB: the bass's energy over 200 Hz, against the note, −20.1 dB at Off, −30.0 dB at 120 Hz and −34.8 dB at 200 Hz. The kick's click over 2 kHz is +5.3 to +5.4 dB in all three.

**CPU.** A first-order filter per channel and a second `pow` per sample when Sustain or Pump are in use: under 3 % of TS.

**A/B.** A kick and bass loop and a full drum bus, Attack +8 and +12 dB, Off against 120 and 200 Hz.

**Tests.** Off bit-identical; at Attack 0 the output equals Sustain and Pump's alone; the model's bass under −30 dB at 200 Hz.

## 5. TS-S3: a softer Clip curve

**Parameter.** `clipCurve` ("Clip curve"), a choice of Standard and Soft, default Standard, appended.

**DSP.** Today's curve (`TsDsp.cpp:41-52`) is linear to −6 dBFS, then a quadratic knee that goes flat at +3.5 dBFS. Written as `y = k + (1 − k)(1 − (1 − t)^n)`, with k the knee and t running from 0 at the knee to 1 at the flat point, today is n = 2. Soft is n = 3, which goes flat at +6.0 dBFS, Envolution's Warmth figure. Both have slope 1 at the knee and 0 at the top.

LIMIT-S6 moves Limit's knee instead. The two share one `fancy-core` function, `kneeClip (x, knee, order)`; each plugin keeps its own existing code for its default, so defaults stay bit-identical.

Model (part 3):

| Sine peak | Output, Standard | Output, Soft | THD (1 kHz), Standard | Soft | Harmonics from the 7th (500 Hz), Standard | Soft |
|---|---|---|---|---|---|---|
| 0 dBFS | −1.16 dBFS | −1.39 | −26.8 dB | −25.3 | | |
| +3 dBFS | −0.03 | −0.26 | −19.3 | −18.7 | −45.1 | −43.4 |
| +4.5 dBFS | | | | | −43.6 | −44.2 |
| +6 dBFS | 0.00 | 0.00 | −13.7 | −14.1 | −42.3 | −44.3 |

The difference is small: Soft starts bending earlier (more distortion on peaks under +3 dBFS) and never goes flat before +6 (less of the high harmonics that hard clipping makes, by about 2 dB, above +4.5). The A/B may well not hear it. If the ABX can't, Soft is taken out before release rather than shipped as a choice that does nothing (D4).

**A/B.** A snare at Attack +12, Clip on, Standard against Soft.

**Tests.** Standard bit-identical; Soft continuous in value and slope, flat from +6.0 dBFS, never above 0 dBFS.

## 6. Layout: the EDIT drawer (mockup 92)

The main page doesn't change. In the EDIT drawer (at (0, 40) in the body at 100 %, drawer coordinates):
- **Focus** (Attack focus), a blue knob as the filter knobs are, at (320, 96, 76, 99), left of Lowpass, in the column of the latency note above it. It shows "Off" at its bottom end.
- **Clip curve**, a fourth row: label at (24, 180, 150, 24), dropdown at (170, 180, 150, 24), as the three rows above.
- The note moves from y 210 to 222 and gains a line: "Focus keeps Attack off the low end. Clip curve Soft rounds peaks up to +6 dBFS."

Tooltips:
- Focus: "Attack acts only above this frequency, so the low end under each hit stays put. Off acts on the whole sound."
- Clip curve: "Standard rounds peaks from −6 dBFS and flattens them at +3.5. Soft rounds them more gently, up to +6."

## 7. TS-7: two bands

Proposed dropped (D6). S2 gives the sound that matters, Attack on the top without moving the low end, with no crossover, no phase change and one control. A KVR user called multiband shapers "weird … unnatural", and nvelope, the shaper most praised for its low end, does it with a filter mixer, as S2 does.

## 8. Decisions for you

- **D1. S1: A or B by the ABX.** The model favours B: it's the only one that makes the tail decay as a shorter sustain should. A is the safer, smaller change. Both get the 6 dB growing-again rule.
- **D2. TS-1 and TS-6 in revision 2** with S1, Speed left as it is (a sixth shorter boost at the fastest settings).
- **D3. Attack focus as a knob in the drawer,** Off to 1 kHz, first order.
- **D4. Clip curve Standard or Soft,** with Soft dropped before release if its ABX can't be heard.
- **D5. The drawer layout of mockup 92.**
- **D6. TS-7 dropped.**

## 9. Order of work and release

One push: revision 2 (TS-1, TS-6, and S1's A and B behind a build switch until the ABX), Attack focus, Clip curve, the drawer, tests (legacy renders for revisions 0 and 1, the parameter count in the host harness and legacy-state tests), manual and checklist. Then the A/Bs on your clips.

## As built (11 December 2026, branch `p6-ts-rev`)

One push, as section 9 says. Code: `plugins/ts/src/TsDsp.*`, `TsProcessor.*`, `TsEditor.*`. Tests: `tests/TsRound2Tests.cpp`, with `tests/LegacyTsV175Dsp.*` (v1.7.5's engine, for revisions 0 and 1). A/B file: `docs/research/phase6/ab/ts-round2.json` (`"old": 1`; Focus and Clip curve are settings, judged in REAPER).

- **S1** is built as both candidates, B behind `TsDsp::negativeSustainHeld` (on); the A/B file renders revision 1 against B. For the A-against-B ABX, a second build with the switch off renders A. B's cut is kept at every Sustain so it's ready when Sustain turns negative; only a negative Sustain reads it.
- **TS-1's hold restarts on peaks within 0.001 dB** of the held one, not only on higher ones. Without it a low note's sampled peaks, which differ by a rounding error or a sampling step, let the hold run out mid-cycle: the bug Comp's and MultiComp's holds had in round 2. 0.001 dB covers sampled peaks of notes up to about 230 Hz.
- **TS-6** runs only while Clip is oversampled and Dry or Listen is in use (target or current above 0), and restarts its oversampler from rest when it starts, under Dry's or Listen's fade-in. Listen's difference uses the matched Dry too; bypass keeps the plain delay, so bypass stays the input itself.
- **S2** switches between the plain gain and the split form only when Focus is settled at Off; turning it on blends the filter in over 20 ms from the plain input, so it doesn't click.
- **S3** is TS's own function, `TsDsp::softerClip`: LIMIT-S6 was built as a knee position (Limit's Shape knob), not the shared `kneeClip` this note planned, so there's nothing to share.
- **Test figures** (`ts-model.py`'s functions, measured as the tests do): the tom at Sustain -12 falls 1.40 dB per 20 ms with B at Length 60, 180 and 300 ms, and sits 12.00 dB under the dry one from 150 ms; the pad after it is untouched from 900 ms; Focus on four kicks over a 70 Hz bass: bass over 200 Hz Off -27.7 dB, 120 Hz -36.7, 200 Hz -42.2 (this test's click differs from the note's, hence the other figures); 25 Hz at Attack +12: revision 1 -18.1 dB THD, revision 2 -171.
