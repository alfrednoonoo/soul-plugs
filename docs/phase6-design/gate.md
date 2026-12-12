# Phase 6 design note: Soul Gate

**Status: approved (user, 8 December 2026): every recommendation, the layouts and the proposed drops** (`README.md`). No code before it's approved.

This note covers everything approved for Gate that still needs a design:

| Item | What | Kind | How it reaches you |
|---|---|---|---|
| GATE-S1 | Open in linear gain | sound fix | revision 2 |
| GATE-S2 | Noise follows the gate's gain | sound fix | revision 2 |
| GATE-S3 | −inf continuous with −79 dB | sound fix | revision 2 |
| GATE-S5 | A soft knee for the expander | parameter, layout | appended, default 0 dB |
| GATE-10 (S4) | Hit decay: the release follows each hit's level | parameter, layout | appended, default 0 % |
| GATE-11 | 24 and 48 dB/oct detector filters | parameter, layout | appended, default 12 dB/oct |
| GATE-14 | A 10 ms lookahead | parameter, layout | appended, default 50 ms |

The reviews: `research/phase6/sound/gate.md` and `research/phase6/gate.md`. Model: `gate-model.py`, beside this note; it reuses round 2's port of `gainFor`. Mockup: `reference/phase6/91__gate_p6_extra_page_mockup.png`, drawn by `design/phase6-mockup-src/gate_extra_page_mockup.py`.

Gate is at DSP revision 1 (v1.7.5: GATE-2, GATE-3, CORE-6, CORE-8). S1 to S3 make **revision 2**. Revisions 0 and 1 keep their code, and their legacy render tests prove it. GATE-8 (De-bleed from the complementary outputs, step 5) is already approved and goes into revision 2 with them; section 5 says how it meets GATE-11's steeper filters. The four parameters are appended with defaults that keep every saved project bit-identical, in any revision.

## 1. GATE-S1: open in linear gain (revision 2)

**Today** (`GateDsp.cpp:498-524`) one curve does both directions: the position is shaped by a raised cosine and applied in dB, `Range × (1 − shaped)`, with −inf running to −120 dB. Opening, the gain stays under −40 dB for the first 61 % of Attack, so the front of the hit is muted and the rise is steeper than the knob says.

**The design.** The machine (`Machine`) gets a direction flag, set when it opens and cleared when it starts closing. `gainFor` then uses:
- **opening:** `floor + (1 − floor) × shaped`, in linear gain, where `floor` is the Range's gain (0 at −inf);
- **closing:** today's curve in dB (with S3's change at −inf).

Open and hold sit at position 1, where both curves give 1, and closed sits at 0, where both give the floor, so nothing moves at the turn points.

**Retrigger.** Only a retrigger during the release (closing to opening, in `stepOver` and `stepTransient`) needs care: the same position gives a different gain on the two curves. At that moment the machine finds the opening position whose gain equals the gain it has, `s' = (g − floor) / (1 − floor)`, `p' = acos (1 − 2s') / π`. That's one `acos` per retrigger, not per sample. Without it, the model shows a +34 dB jump half-way through a release at −inf.

**Duck mode** mirrors it: the ducking edge (attack) goes `1 − (1 − floor) × shaped` in linear gain, and the recovery keeps today's dB curve. Multiband: each band's floor is its own share of the Range (`curveRangeDb × depth`). The expander (Ratio under inf:1) and Upward don't use this curve and don't change.

Model (part 1), ms from the start of the attack:

| Attack, Range | Curve | −40 dB | −20 dB | −6 dB | −1 dB |
|---|---|---|---|---|---|
| 0.5 ms, −inf (default Attack) | today | 0.31 | 0.38 | 0.44 | 0.48 |
| | S1 | 0.04 | 0.10 | 0.27 | 0.40 |
| 2 ms, −inf | today | 1.23 | 1.48 | 1.73 | 1.90 |
| | S1 | 0.15 | 0.42 | 1.02 | 1.58 |
| 5 ms, −inf | today | 3.04 | 3.67 | 4.29 | 4.73 |
| | S1 | 0.33 | 1.04 | 2.52 | 3.94 |
| 5 ms, −40 dB | today | | 2.50 | 3.75 | 4.50 |
| | S1 | | 0.98 | 2.50 | 3.94 |

A 60 Hz tone opened at its peak, energy above 1 kHz in the next 30 ms: Attack 0.5 ms −36.5 dB today, −41.7 dB with S1; 2 ms −43.1 against −66.7 dB; 5 ms −62.7 against −84.6 dB. So S1 lets the hit through sooner and clicks less at every Attack.

**CPU.** One `pow` fewer per sample while opening. None otherwise.

**A/B.** A close-miked kick and a snare with spill, Lookahead off, Attack 0.5, 2 and 5 ms, Range −inf, revision 1 against 2.

**Tests.** At Attack 2 ms, a 60 Hz tone opened at its peak puts under −60 dB of its energy above 1 kHz; at Attack 5 ms, −20 dB within 1.1 ms; a retrigger half-way through a release moves the gain by under 0.01 dB in a sample, in Level and Transient detector modes and in Duck; revisions 0 and 1 unchanged.

## 2. GATE-S2: Noise follows the gate's gain (revision 2)

**Today** the Noise fader's noise is multiplied by the open amount `shaped` (`:1255`, `:1305`, `:1335`), linear in gain, while the audio closes in dB. At Release 100 ms and Range −inf the audio is 20 dB down after 33 ms (with S3) and the Noise after 80 ms, a separate hiss tail.

**The design.** The open amount written to `openRing` becomes the gate's own gain, normalised so it's 0 when shut and 1 when open:
- Gate: `(g − floor) / (1 − floor)`;
- Duck: `(1 − g) / (1 − floor)`, the depth of the duck;
- several bands: the largest of the bands' amounts (bands whose floor is 1, never gated, are skipped);
- Upward and the expander: today's `shaped`, unchanged (the review didn't look at them, and in Upward the gain isn't a gate's).

At −inf the amount is the gain itself, so Noise and audio fall together. At a shallow Range the Noise still reaches 0 when the gate shuts, as the manual says.

Model (part 2), Release 100 ms, ms until 20 dB down:

| Range | Audio | Noise today | Noise S2 |
|---|---|---|---|
| −inf | 33.3 | 79.5 | 33.3 |
| −20 dB | (reaches its floor at 100) | 79.5 | 64.6 |

**CPU.** None: one subtraction and one multiply where today has a `cos`.

**A/B.** A snare with Noise at −20 dB, Release 100 and 300 ms, Range −inf and −20 dB.

**Tests.** At −inf, Noise and audio pass −20 dB within 1 ms of each other; Noise exactly 0 when shut at any Range.

## 3. GATE-S3: −inf continuous with −79 dB (revision 2)

**Today** a Range at or below −80 dB is −inf and its curve runs to −120 dB (`GateDsp.h:27-28`), so one knob step from −79 to −inf shortens the audible release by a fifth.

**The design.** At −inf the release curve is the −80 dB curve less its floor, `10^(−80(1 − s)/20) − 10^(−4) (1 − s)`, still exact 0 when shut. With several bands, a band whose share of −inf is less than all of it (depth under 100 %) gets the plain curve at `−80 × depth` dB, so it never needs the subtraction; at 100 % it gets this one. S1's opening at −inf is linear from 0 and needs nothing more.

Model (part 3), Release 100 ms, time to −40 dB: −79 dB 50.4 ms; −inf today 39.2 ms; −inf with S3 50.0 ms.

**A/B.** Toms with cymbal spill, Release 100 ms, Range −inf.

**Tests.** Time to −40 dB at Release 100 ms within 1 ms between Range −79 and −inf; exact 0 at the end of the release.

## 4. GATE-S5: a soft knee for the expander

**Parameter.** `knee` ("Knee"), 0 to 20 dB, step 0.1, default 0, appended. 0 is today's hard knee, bit for bit.

**DSP.** In the expander (`:1139-1177`), with x the held level less Threshold (dB), R the Ratio and W the Knee, the gain in dB before the Range clamp is:
- x ≤ −W/2: (R − 1) x, as today;
- −W/2 < x < W/2: −(R − 1)(x − W/2)² / (2W);
- x ≥ W/2: 0.

That's Soul Comp's quadratic knee turned over; value and slope are continuous at both edges (model part 4). At 2:1 and Knee 10 dB the gain is −1.25 dB at Threshold and −0.31 dB 2.5 dB above it. The Hold (GATE-3) and the one-pole in dB are unchanged. Knee does nothing at Ratio inf:1 (the gate's own curve) or in Upward, and is greyed there.

**CPU.** None at 0 dB (the branch is skipped); a square in the knee region otherwise.

**A/B.** A vocal with breaths, Ratio 2:1 and 4:1, Range −20 dB, Knee 0 against 10 dB.

**Tests.** 0 dB bit-identical; the static curve continuous in value and slope; the gain at Threshold is −(R − 1) W / 8 dB.

## 5. GATE-11 and GATE-8: steeper detector filters, and De-bleed from complementary outputs

**Parameter.** `detSlope` ("Filter slope"), a choice of 12, 24 and 48 dB/oct, default 12, appended, not automatable (it changes the filters' order).

**DSP.** The detector's Highpass and Lowpass become Butterworth cascades of one, two or four second-order sections, each section's Q from the Butterworth table (Soul DS already builds these). Each section is today's SVF, so the blend-out at the knobs' off ends, CORE-8's off filters and the smoothing all work as they do. Preview filter hears the steeper filters, since it plays the detector.

**De-bleed** (GATE-8, revision 2). Today "outside" is `input − filtered`, which counts a wanted tone near the corner as bleed. GATE-8 takes the complementary output instead: Butterworth low- and high-pass of the same order and corner are power-complementary (|HP|² + |LP|² = 1, model part 6). At 12 dB/oct the SVF gives the other output for free. At 24 and 48 dB/oct the complementary filter is a second cascade, built only while De-bleed is above 0.

Model (part 6), a 100 Hz kick under a 400 Hz Highpass: heard at −24.1 dB (12 dB/oct), −48.2 dB (24) and −96.3 dB (48).

**CPU.** Measured in the build. Each section is about what the one SVF costs today, per filter and channel, and only filters that are on run; 48 dB/oct with both filters and De-bleed is sixteen sections per channel against today's two. Expected well under 0.1x Comp.

**Layout.** The Extra page (section 8).

**Tests.** 12 dB/oct bit-identical (revision 1); at 48 dB/oct, a 100 Hz tone under a 400 Hz Highpass reaches the detector at −90 dB or less; GATE-8's case (a wanted tone at 1.2x the Highpass) raises the threshold by under 0.3 dB at every slope.

## 6. GATE-10: Hit decay

**Parameter.** `hitDecay` ("Hit decay"), 0 to 100 %, default 0, appended. 0 is today's, bit for bit.

**DSP.** Each hit's peak is measured as Velocity from level measures it (`velocityPeak`, over the Velocity window after the opening), whether or not MIDI is on. The gate keeps the typical hit as a running mean in dB over hits (each new hit moves it an eighth of the way, starting from the first hit). The release that follows the hit is

`Release × 2^(Hit decay × (hit − typical) / 6 dB)`, clamped to 1/4 .. 4×.

So at 100 % a hit 6 dB over the typical one releases twice as long and one 6 dB under it half as long; the typical hit gets the Release you set. The peak is known within the window (5 ms at most), long before the release starts (after Hold). It works in Gate and Duck, in Level and Transient detection and with MIDI trigger (the note's velocity stands in for the peak). Several bands share the one multiplier, from the full-band detector, as the velocity does. The expander and Upward don't use the machine's release and don't change.

Model (part 5), alternating hits 12 dB apart, 100 %, Release 100 ms: the loud ones settle at 201 ms and the soft ones at 46 ms. A soft hit right after a run of loud ones gets 25 ms, the 1/4 clamp, while the mean catches up.

Why louder means longer: a louder hit's natural decay stays above the spill for longer, and Oxford Drum Gate 2's Adaptive Decay works the same way ("softer hits ring naturally and harder hits are controlled proportionally").

**A/B.** Toms played at mixed strength, Release 150 ms, Hit decay 0 against 50 and 100 %.

**Tests.** 0 bit-identical; two hits 12 dB apart at 100 % release over times whose ratio is 4 once the mean has settled; the multiplier within its clamp.

## 7. GATE-14: a 10 ms lookahead

**Parameter.** `lookLength` ("Lookahead length"), a choice of 50 and 10 ms, default 50, appended, not automatable (it changes the latency).

**DSP.** The delay ring keeps its 50 ms size; the read point moves to 10 ms. Pre-open is limited to the length (its knob keeps its value, and the value text shows the limited one, such as "10.0 ms"). `noteLatenessMs` and the reported latency use the length. With Lookahead off, nothing changes.

Model (part 7): 2400 samples at 48 kHz for 50 ms, 480 for 10 ms.

**Layout.** The Extra page; the top row's "(+50 ms latency)" shows the length chosen.

**Tests.** Latency 480 samples at 48 kHz with 10 ms; Pre-open limited to it; 50 ms bit-identical.

## 8. Layout: an Extra page in the EDIT drawer (mockup 91)

The drawer is full (MIDI trigger, Learn and Ceiling on the left, Ratio and De-bleed on the right), and the main layout can't change, so the drawer gets two pages, as MultiComp's does in its note: **General**, today's drawer unchanged, and **Extra**, the four new controls. A segment in the drawer's header picks the page, at drawer (90, 13, 150, 22), right of "EDIT". The page isn't a parameter; the drawer opens on General.

Extra, in drawer coordinates (the drawer is at (120, 359) in the body at 100 %):
- "Filter slope" at (18, 50), dropdown (108, 50, 120, 24), as the Ceiling row;
- "Lookahead" at (18, 86), dropdown (108, 86, 120, 24);
- a note at (18, 122, 220, 44): "Filter slope steepens Lowpass and Highpass. Lookahead sets the latency when it's on: 10 ms suits drums.";
- "Knee" at (296, 40, 90, 99), Ratio's place, and "Hit decay" at (396, 40, 90, 99), De-bleed's; both yellow, as Ratio;
- a note at (300, 160, 190, 44): "Knee rounds the expander's corner (Ratio under inf:1). Hit decay gives louder hits a longer release."

Tooltips:
- Knee: "Rounds the expander's corner over this many dB around Threshold, so it starts to turn the sound down gently. No effect at inf:1."
- Hit decay: "Louder hits release longer and softer hits sooner, around Release for a typical hit. At 100 %, a hit 6 dB louder releases twice as long."
- Filter slope: "How steeply Lowpass and Highpass cut what the detector hears."
- Lookahead: "How far ahead the gate looks when Lookahead is on. This is the latency it adds."

## 9. Decisions for you

- **D1. S1, S2 and S3 together in revision 2,** with GATE-8 (recommended).
- **D2. S2 leaves Upward and the expander's Noise as they are.**
- **D3. Knee 0 to 20 dB,** greyed at inf:1 and in Upward.
- **D4. Hit decay louder-is-longer,** 6 dB a doubling at 100 %, around a running typical hit, clamped 1/4 to 4×.
- **D5. Filter slope 12, 24, 48 dB/oct,** De-bleed's complementary filter of the same order.
- **D6. Lookahead length 50 or 10 ms** (no other lengths).
- **D7. An Extra page in the EDIT drawer** for the four controls (mockup 91).

## 10. Order of work and release

One push: revision 2 (S1 to S3, GATE-8), the four parameters, the Extra page, tests (the legacy render tests for revisions 0 and 1, the parameter count in the host harness and legacy-state tests), manual and checklist. Then the A/Bs on your clips.

## As built (11 December 2026, branch `p6-gate-rev`)

- As designed, with these details:
  - S3 is built for every Range, not only -inf: the curve runs to max(-80 dB, Range) less max(0, 10^-4 - the Range's gain), so the floor is always the Range's own gain and a Range moving through -80 dB has no step.
  - S1's retrigger and S2's Noise take Duck's formula when the Gate/Duck blend is at or over half (it is only between the two during the 1 ms switch).
  - GATE-8 at 12 dB/oct uses the SVF's other output; while both cuts are on, "outside" is the sum of the two complementary outputs' mean squares.
  - Hit decay's peak is the detector's (band 0's filtered signal; with bands, the unsplit key), measured over the Velocity window from the opening; with the MIDI trigger, the note's velocity maps to -60..0 dB as Velocity from level does. `IncomingNote` gained a `velocity` field.
  - Pre-open's value text still shows the knob's value; the DSP limits it to the length (the manual says so).
  - Knee dims at inf:1 and also in Duck and with the Transient detector, where the expander doesn't run; Filter slope dims with Bands 2 or 3.
- Tests: `tests/GateRound2Tests.cpp` (S1 timing and retrigger, S2 against the gain to 1e-5, S3, the knee curve, the slopes and GATE-8's case, Hit decay's 4.39 ratio, the 10 ms latency, the parameters); four revision-1 tests in `GateP6Tests.cpp` pinned to 1.
- CPU (`gate round 2 cpu`): to be filled in from the CI run.
- A/B: `docs/research/phase6/ab/gate-round2.json`.
- Round 2 screen (user, 12 December 2026): S3's `difference.wav` (test 24, the break) not heard at mixing volume, so S3 ships without an ABX. S1, S2 and GATE-8 were heard and go to the ABX.
